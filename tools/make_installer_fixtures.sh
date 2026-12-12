#!/bin/sh
# tests/installers/ 의 설치 프로그램 시험 파일을 다시 만든다 (--selftest가 쓴다).
# 필요: x86_64-w64-mingw32-gcc, makensis(amd64 스텁), wixl(msitools), zip
set -e
here="$(cd "$(dirname "$0")/.." && pwd)"
out="$here/tests/installers"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"

# 가짜 VST2: VSTPluginMain을 내보내기만 한다 (검사·로딩 시험용이 아니라 '찾기' 시험용)
cat > "$work/vst2.c" <<'C'
__declspec(dllexport) void* VSTPluginMain (void* host) { (void) host; return 0; }
C
x86_64-w64-mingw32-gcc -shared -s -Os -o "$work/PDFakeVst2.dll" "$work/vst2.c"
# 가짜 VST3: GetPluginFactory를 내보내는 묶음
cat > "$work/vst3.c" <<'C'
__declspec(dllexport) void* GetPluginFactory (void) { return 0; }
C
x86_64-w64-mingw32-gcc -shared -s -Os -o "$work/PDFakeVst3.vst3" "$work/vst3.c"
mkdir -p "$work/PDFake.vst3/Contents/x86_64-win"
cp "$work/PDFakeVst3.vst3" "$work/PDFake.vst3/Contents/x86_64-win/PDFake.vst3"
# 플러그인이 아닌 .dll (찾기에서 빠져야 한다)
cat > "$work/dep.c" <<'C'
__declspec(dllexport) int helper (void) { return 1; }
C
x86_64-w64-mingw32-gcc -shared -s -Os -o "$work/PDHelper.dll" "$work/dep.c"

# NSIS (64비트 설치 프로그램): VST2는 Program Files\VSTPlugins, VST3는 Common Files\VST3
cat > "$work/setup.nsi" <<'N'
Unicode true
Target amd64-unicode
SetCompressor /SOLID lzma
Name "PocketDAW Fake Plugin"
OutFile "pd-fake-nsis-setup.exe"
RequestExecutionLevel admin
InstallDir "$PROGRAMFILES64\PocketDAW Fake"
Section
  SetOutPath "$PROGRAMFILES64\VSTPlugins\PocketDAW Fake"
  File "PDFakeVst2.dll"
  File "PDHelper.dll"
  SetOutPath "$COMMONFILES64\VST3\PDFake.vst3\Contents\x86_64-win"
  File "PDFake.vst3\Contents\x86_64-win\PDFake.vst3"
SectionEnd
N
(cd "$work" && makensis -V2 setup.nsi)
cp "$work/pd-fake-nsis-setup.exe" "$out/"

# MSI
cat > "$work/setup.wxs" <<'W'
<?xml version="1.0" encoding="utf-8"?>
<Wix xmlns="http://schemas.microsoft.com/wix/2006/wi">
  <Product Id="*" Name="PocketDAW Fake MSI" Language="1033" Version="1.0.0" Manufacturer="PocketDAW" UpgradeCode="6f1c3f0e-5b7a-4a8e-9c2d-2a1f4e7b9c11">
    <Package InstallerVersion="200" Compressed="yes" />
    <Media Id="1" Cabinet="fake.cab" EmbedCab="yes" />
    <Directory Id="TARGETDIR" Name="SourceDir">
      <Directory Id="ProgramFiles64Folder">
        <Directory Id="VSTDIR" Name="VSTPlugins">
          <Directory Id="APPDIR" Name="PocketDAW Fake MSI">
            <Component Id="Plugin" Guid="3a9e2f1c-7d4b-4c6a-8e5f-1b2c3d4e5f60" Win64="yes">
              <File Id="PluginDll" Name="PDFakeMsiVst2.dll" Source="PDFakeVst2.dll" KeyPath="yes" />
            </Component>
          </Directory>
        </Directory>
      </Directory>
    </Directory>
    <Feature Id="Main" Level="1"><ComponentRef Id="Plugin" /></Feature>
  </Product>
</Wix>
W
(cd "$work" && wixl -a x64 -o pd-fake.msi setup.wxs)
cp "$work/pd-fake.msi" "$out/"

# zip이 붙은 자기 압축 .exe (실행 부분 + zip)
cat > "$work/stub.c" <<'C'
int main (void) { return 0; }
C
x86_64-w64-mingw32-gcc -s -Os -o "$work/stub.exe" "$work/stub.c"
(cd "$work" && mkdir -p sfx/PDFakeSfx && cp PDFakeVst2.dll sfx/PDFakeSfx/PDFakeSfxVst2.dll && cp PDHelper.dll sfx/PDFakeSfx/ && cd sfx && zip -qr ../payload.zip PDFakeSfx)
cat "$work/stub.exe" "$work/payload.zip" > "$out/pd-fake-zipsfx.exe"
# 실행 부분 길이만큼 zip 오프셋을 고친다 (진짜 SFX처럼)
(cd "$out" && zip -qA pd-fake-zipsfx.exe)

ls -l "$out"
