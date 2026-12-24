/* 소리를 다듬는 데 쓰는 느린 반복문들 (dsp.py 가 처음 쓸 때 컴파일한다) */
#include <math.h>
#include <stdlib.h>

/* 스테레오를 함께 누르는 컴프레서 (봉우리 따라가기, 부드러운 무릎). x = 채널을 번갈아 담은 배열 */
void compress(double* x, long n, int ch, double sr, double thr_db, double ratio, double knee, double attack, double release)
{
    const double a = exp(-1.0 / (attack * sr)), r = exp(-1.0 / (release * sr));
    double env = 0.0; /* 줄이는 양 (dB) */
    for (long i = 0; i < n; ++i)
    {
        double peak = 0.0;
        for (int c = 0; c < ch; ++c)
            peak = fmax(peak, fabs(x[i * ch + c]));
        const double over = 20.0 * log10(peak + 1e-9) - thr_db;
        double want = 0.0;
        if (over > knee / 2)
            want = over * (1.0 - 1.0 / ratio);
        else if (over > -knee / 2)
            want = (1.0 - 1.0 / ratio) * (over + knee / 2) * (over + knee / 2) / (2 * knee);
        env = want > env ? a * env + (1 - a) * want : r * env + (1 - r) * want;
        const double g = pow(10.0, -env / 20.0);
        for (int c = 0; c < ch; ++c)
            x[i * ch + c] *= g;
    }
}

/* 앞부분(타격)과 뒷부분(울림)의 크기를 따로 바꾼다: 빠른 봉우리와 느린 봉우리의 차이 */
void transient(double* x, long n, int ch, double sr, double attack_db, double sustain_db)
{
    const double fa = exp(-1.0 / (0.0005 * sr)), sa = exp(-1.0 / (0.02 * sr)), re = exp(-1.0 / (0.08 * sr));
    double fast = 0.0, slow = 0.0;
    for (long i = 0; i < n; ++i)
    {
        double p = 0.0;
        for (int c = 0; c < ch; ++c)
            p = fmax(p, fabs(x[i * ch + c]));
        fast = p > fast ? fa * fast + (1 - fa) * p : re * fast + (1 - re) * p;
        slow = p > slow ? sa * slow + (1 - sa) * p : re * slow + (1 - re) * p;
        const double t = fast > 1e-9 ? fmin(1.0, fmax(0.0, (fast - slow) / fast)) : 0.0; /* 1 = 막 때린 순간 */
        const double g = pow(10.0, (attack_db * t + sustain_db * (1.0 - t)) / 20.0);
        for (int c = 0; c < ch; ++c)
            x[i * ch + c] *= g;
    }
}

/* 공명하는 오실레이터 하나 (808 의 브리지드 T 처럼 때리면 울린다): 음높이가 f1 → f0 로 떨어진다 */
void ring(double* out, long n, double sr, double f0, double f1, double fall, double decay, double phase)
{
    double ph = phase;
    for (long i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double f = f0 + (f1 - f0) * exp(-t / fall);
        out[i] += sin(ph) * exp(-t / decay);
        ph += 2.0 * M_PI * f / sr;
    }
}

/* 짧은 방 울림: 되먹임 지연 여덟 개 (FDN) */
void reverb(const double* in, double* outL, double* outR, long n, double sr, double size, double decay, double damp)
{
    static const double base[8] = { 0.0297, 0.0371, 0.0411, 0.0437, 0.0531, 0.0613, 0.0683, 0.0797 };
    long len[8], pos[8]; double* line[8]; double lp[8], g[8];
    for (int k = 0; k < 8; ++k)
    {
        len[k] = (long) (base[k] * size * sr) | 1;
        line[k] = (double*) calloc((size_t) len[k], sizeof(double));
        pos[k] = 0; lp[k] = 0.0;
        g[k] = pow(10.0, -3.0 * (len[k] / sr) / decay);
    }
    for (long i = 0; i < n; ++i)
    {
        double v[8], sum = 0.0;
        for (int k = 0; k < 8; ++k)
        {
            const double d = line[k][pos[k]];
            lp[k] = d + damp * (lp[k] - d);
            v[k] = lp[k] * g[k];
            sum += v[k];
        }
        outL[i] = v[0] - v[2] + v[4] - v[6];
        outR[i] = v[1] - v[3] + v[5] - v[7];
        for (int k = 0; k < 8; ++k)
        {
            line[k][pos[k]] = in[i] + v[k] - sum * 0.25; /* 하우스홀더 섞기 */
            pos[k] = (pos[k] + 1) % len[k];
        }
    }
    for (int k = 0; k < 8; ++k) free(line[k]);
}
