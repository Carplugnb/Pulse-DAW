package com.winlator.xconnector;

import java.io.File;

/** Pulse: 소켓 자리. '@' 로 시작하면 추상 소켓 (안드로이드 앱에는 /tmp 가 없다). */
public class UnixSocketConfig {
    public static final String SYSVSHM_SERVER_PATH = "/tmp/.sysvshm/SM0";
    public static final String XSERVER_PATH = "/tmp/.X11-unix/X0";
    public static final String VORTEK_SERVER_PATH = "/tmp/.vortek/V0";
    public final String path;

    private UnixSocketConfig(String path) {
        this.path = path;
    }

    /** 추상 이름 (앞의 '@' 가 0 바이트가 된다). */
    public static UnixSocketConfig createAbstract(String name) {
        return new UnixSocketConfig("@" + name);
    }

    public static UnixSocketConfig create(String rootPath, String relativePath) {
        File socketFile = new File(rootPath, relativePath);
        File dir = socketFile.getParentFile();
        if (dir != null) dir.mkdirs();
        socketFile.delete();
        return new UnixSocketConfig(socketFile.getPath());
    }
}
