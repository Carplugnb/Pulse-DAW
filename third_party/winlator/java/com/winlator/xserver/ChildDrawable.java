package com.winlator.xserver;

/**
 * 겉창 그림 위에 얹는, GPU 로 그린 자식 창.
 *
 * Pulse: 그림 대신 창 번호를 적어 둔다. 자식 창 크기가 바뀌면 그림이 새것으로 바뀌고, 창이 없어지면 그림도 없어지므로
 * 그릴 때마다 지금 그림을 찾는다 (예전에는 없어진 그림을 까맣게 얹었다).
 */
public class ChildDrawable {
    public final int id;
    public short x;
    public short y;

    public ChildDrawable(int id, int x, int y) {
        this.id = id;
        this.x = (short)x;
        this.y = (short)y;
    }

    /** 지금 그림. 창이 없어졌거나, 겉창 안으로 돌아왔거나, 아직 아무것도 그리지 않았으면 null (밑의 그림이 보이게 둔다). */
    public Drawable resolve(XServer xServer) {
        Drawable drawable = xServer.drawableManager.getDrawable(id);
        return drawable != null && drawable.isOffscreenStorage() && drawable.isDrawn() ? drawable : null;
    }
}
