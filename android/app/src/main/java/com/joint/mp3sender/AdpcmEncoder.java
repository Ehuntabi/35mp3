package com.joint.mp3sender;

/** Codificador IMA ADPCM (4 bits/muestra) compatible con main/adpcm.c.
 *  El flujo empieza con una cabecera de 4 bytes (predictor int16 LE, indice
 *  de paso, 0) y despues dos nibbles por byte: bajo primero, alto despues. */
public final class AdpcmEncoder {
    private static final int[] INDEX_TABLE = {
        -1, -1, -1, -1, 2, 4, 6, 8,
        -1, -1, -1, -1, 2, 4, 6, 8,
    };
    private static final int[] STEP_TABLE = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41,
        45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
        209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
        796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
        2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
        7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
        20350, 22385, 24623, 27086, 29794, 32767,
    };

    private int pred;
    private int stepIndex;

    /** Reinicia el estado con la primera muestra (predictor inicial). */
    public void reset(short firstSample) {
        pred = firstSample;
        stepIndex = 0;
    }

    /** Codifica una muestra (despues de la primera) y devuelve su nibble 0..15. */
    public int encodeSample(short sample) {
        int step = STEP_TABLE[stepIndex];
        int diff = (int) sample - pred;
        int code = 0;
        if (diff < 0) {
            code = 8;
            diff = -diff;
        }
        if (diff >= step) {
            code |= 4;
            diff -= step;
        }
        if (diff >= (step >> 1)) {
            code |= 2;
            diff -= step >> 1;
        }
        if (diff >= (step >> 2)) {
            code |= 1;
        }
        int d = step >> 3;
        if ((code & 1) != 0) d += step >> 2;
        if ((code & 2) != 0) d += step >> 1;
        if ((code & 4) != 0) d += step;
        if ((code & 8) != 0) pred -= d;
        else pred += d;
        if (pred > 32767) pred = 32767;
        if (pred < -32768) pred = -32768;
        stepIndex += INDEX_TABLE[code & 7];
        if (stepIndex < 0) stepIndex = 0;
        if (stepIndex > 88) stepIndex = 88;
        return code & 0x0F;
    }
}
