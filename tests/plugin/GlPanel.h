#pragma once

/** 시험 신스의 OpenGL 그림 칸 (Windows 만). HWND 를 돌려주고, 실패하면 nullptr. 없애는 것은 받은 쪽(HWNDComponent)이 한다. */
void* pdCreateGlPanel();
