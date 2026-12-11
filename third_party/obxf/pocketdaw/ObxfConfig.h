// PocketDAW: OB-Xf를 플러그인이 아니라 앱 안에 넣어서, 플러그인 빌드가 정해 주던 값을 여기서 정한다.
#pragma once
#ifndef JucePlugin_Name
 #define JucePlugin_Name "OB-Xf"
 #define JucePlugin_IsSynth 1
 #define JucePlugin_IsMidiEffect 0
 #define JucePlugin_WantsMidiInput 1
 #define JucePlugin_ProducesMidiOutput 0
#endif
#ifndef OBXF_VERSION_STR
 #define OBXF_VERSION_STR "1.1.0"
#endif
