// PocketDAW: CLAP 형식은 쓰지 않으므로 Dexed가 상속하는 빈 껍데기만 둔다.
#pragma once
namespace clap_juce_extensions
{
    struct clap_properties
    {
        virtual ~clap_properties() = default;
    };
}
