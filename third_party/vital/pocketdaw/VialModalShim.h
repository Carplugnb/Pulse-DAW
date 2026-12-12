// PocketDAW: 안드로이드처럼 모달 루프가 없는 곳에서 Vital의 동기식 파일 선택·알림 창을 대신한다.
// Vital 코드는 "고르면 바로 결과를 쓰는" 동기식 FileChooser를 쓰는데, 안드로이드에서는 그럴 수 없고
// 고른 파일도 content:// 주소라 Vital이 기대하는 경로가 아니다. 그래서 일단 이 기능들은 쓸 수 없다고
// 알려 주고 아무것도 고르지 않은 것으로 돌려준다. (프리셋 고르기는 PocketDAW 쪽 목록으로 한다.)
#pragma once

#if ! JUCE_MODAL_LOOPS_PERMITTED

class PocketdawVialFileChooser : public juce::FileChooser
{
public:
    using juce::FileChooser::FileChooser;

    bool browseForFileToOpen (juce::FilePreviewComponent* = nullptr)   { return unavailable(); }
    bool browseForMultipleFilesToOpen (juce::FilePreviewComponent* = nullptr) { return unavailable(); }
    bool browseForFileToSave (bool)                                     { return unavailable(); }
    bool browseForDirectory()                                           { return unavailable(); }

private:
    static bool unavailable()
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "VitaRM",
            juce::String::fromUTF8 ("이 기기에서는 VitaRM 안에서 파일을 열거나 저장할 수 없어요. "
                                    "프리셋은 PocketDAW의 프리셋 목록에서 골라 주세요."));
        return false;
    }
};

 #define FileChooser PocketdawVialFileChooser
 #define showNativeDialogBox(title, message, cancel) showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, message)

#endif
