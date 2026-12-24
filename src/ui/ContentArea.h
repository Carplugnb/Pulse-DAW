#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

/** 전체 화면을 칸보다 크게 놓고 그 일부만 그릴 수 있는 플러그인 화면 (PocketDAW 의 키워 보기).
    자기 OpenGL 로 그리는 화면은 부모가 잘라 낼 수 없어서 스스로 해야 한다. */
struct ContentAreaEditor {
  virtual ~ContentAreaEditor() = default;

  /** area: 전체 화면이 놓일 자리 (이 컴포넌트의 좌표, 밖으로 나가도 된다). 비어 있으면 컴포넌트에 꼭 맞춘다.
      settled: 손을 뗐다. 새 크기로 또렷하게 다시 그린다. 그 전에는 있던 그림을 늘여 보여 준다. */
  virtual void setContentArea(juce::Rectangle<float> area, bool settled) = 0;
};
