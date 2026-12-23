package com.joint.mp3sender;

/** Estado compartido entre el servicio y la pantalla (solo texto/booleanos). */
public final class SenderState {
    private SenderState() {}

    public static volatile boolean serviceRunning;
    public static volatile boolean streaming;
    public static volatile boolean error;
    public static volatile String phase = "Sin transmitir";
    public static volatile String detail = "";
    public static volatile int packets;
    public static volatile int dropped;

    public static void reset() {
        serviceRunning = false;
        streaming = false;
        error = false;
        phase = "Sin transmitir";
        detail = "";
        packets = 0;
        dropped = 0;
    }
}
