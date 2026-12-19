package com.winlator.winhandler;

/** Pulse: Winlator 의 Wine 쪽 도우미(winhandler.exe)는 쓰지 않는다. 창 앞으로 · 상대 마우스는 아무 일도 하지 않는다. */
public class WinHandler {
    public void mouseEvent(int flags, int dx, int dy, int wheelDelta) {}
    public void bringToFront(String className, long handle) {}
}
