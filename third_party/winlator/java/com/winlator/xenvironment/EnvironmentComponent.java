package com.winlator.xenvironment;

public abstract class EnvironmentComponent {
    public abstract void start();

    public abstract void stop();

    public void onPause() {}

    public void onResume() {}
}