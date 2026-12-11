#!/usr/bin/env python3
"""안드로이드 빌드 전에 JUCE에 작은 고침을 넣는다. 여러 번 돌려도 한 번만 들어간다.

  tools/patch_juce_android.py <JUCE modules 폴더>

1. Oboe 스트림에 ADPF 성능 힌트를 켠다 (Oboe 1.9+, Android 13+에서 동작, 그 밖엔 무시됨).
   신스 보이스가 갑자기 늘어 한 블록 일이 커질 때 스케줄러가 CPU 클럭을 미리 올려
   스냅드래곤처럼 클럭을 낮게 쉬게 하는 기기에서 첫 몇 블록이 끊기는 것을 줄인다.
"""
import sys
from pathlib import Path

modules = Path(sys.argv[1])
oboe = modules / "juce_audio_devices" / "native" / "juce_Oboe_android.cpp"
src = oboe.read_text(encoding="utf-8")

marker = "PocketDAW: ADPF"
anchor = """                stream->setBufferSizeInFrames (newBufferSize);
            }
"""
insert = anchor + """
            // PocketDAW: ADPF 성능 힌트 (부하가 늘 때 클럭을 빨리 올린다)
            if (stream != nullptr)
                stream->setPerformanceHintEnabled (true);
"""

if marker in src:
    print("Oboe ADPF: 이미 적용됨")
elif src.count(anchor) == 1:
    oboe.write_text(src.replace(anchor, insert), encoding="utf-8")
    print("Oboe ADPF: 적용")
else:
    sys.exit("Oboe ADPF: 넣을 자리를 못 찾음 (JUCE 버전이 바뀌었나요?)")
