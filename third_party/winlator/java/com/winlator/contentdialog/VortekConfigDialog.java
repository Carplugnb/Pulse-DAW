package com.winlator.contentdialog;

/** Pulse: Vortek 설정 창 대신 기본값만. */
public class VortekConfigDialog {
    public enum PresentMode { IMMEDIATE, MAILBOX, FIFO, FIFO_RELAXED }
    public static final PresentMode DEFAULT_PRESENT_MODE = PresentMode.MAILBOX;
    public static final String DEFAULT_VK_MAX_VERSION = "1.3";
}
