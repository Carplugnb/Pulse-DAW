// 로봇 목소리로 문장을 불러 16 kHz 소리로 적는다 (앱 없이). hear.py 가 이것을 지어 쓴다.
//   say <문장 파일: "ko 안녕하세요" 한 줄에 하나> <나가는 float 파일>  → 문장마다 표본 수를 한 줄씩
#include "../../src/plugins/voice/Singer.h"
#include <fstream>
#include <iostream>
#include <pmmintrin.h>
#include <xmmintrin.h>

using namespace pd::voice;

int main (int argc, char** argv)
{
    if (argc < 3)
        return 1;
    _MM_SET_FLUSH_ZERO_MODE (_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE (_MM_DENORMALS_ZERO_ON);
    constexpr int rate = 48000;
    constexpr double each = 0.18; // 말하듯이: 음절 하나의 길이
    std::ifstream lines (argv[1]);
    std::ofstream out (argv[2], std::ios::binary);
    RobotVoice voice;
    for (std::string line; std::getline (lines, line);)
    {
        const auto base = line.compare (0, 2, "ko") == 0 ? 55.0f : 57.0f;
        std::vector<Note> notes;
        std::string word;
        auto t = 0.3;
        auto i = 0;
        const auto flush = [&]
        {
            for (const auto& s : lyrics::split (word))
            {
                const auto length = s.coda.empty() ? each : each * 1.35;
                notes.push_back ({ t, t + length, base + (i % 5 == 0 ? 2.0f : i % 5 == 3 ? -1.0f : 0.0f) - 0.12f * (float) i, 0.8f, lyrics::encode (s.text) });
                t += length;
                ++i;
            }
            t += word.empty() ? 0.0 : 0.10;
            word.clear();
        };
        for (const auto c : line.substr (3))
            if (c == ' ') flush();
            else word += c;
        flush();

        Style style;
        style.vibrato = 0.0f;
        style.sway = 0.1f;
        const auto plan = makePlan (notes, voice);
        std::vector<float> sung ((size_t) ((plan->length + 0.4) * rate));
        Synth synth;
        synth.prepare ((float) rate);
        Reader reader;
        for (int at = 0; at < (int) sung.size(); at += 512)
            synth.render (sung.data() + at, std::min (512, (int) sung.size() - at), [&] (int k, Moment& m, Character&, float& hz)
                          { return reader.at (*plan, (double) (at + k + Synth::ahead) / rate, style, m, hz); });
        // 48 → 16 kHz
        std::vector<float> low (sung.size() / 3);
        for (size_t k = 0; k < low.size(); ++k)
        {
            auto sum = 0.0f, weight = 0.0f;
            for (int j = -8; j <= 8; ++j)
            {
                const auto from = (int) k * 3 + j;
                if (from < 0 || from >= (int) sung.size())
                    continue;
                const auto a = 3.14159265f * (float) j / 3.0f;
                const auto w = (j == 0 ? 1.0f : std::sin (a) / a) * (0.54f + 0.46f * std::cos (3.14159265f * (float) j / 9.0f));
                sum += sung[(size_t) from] * w;
                weight += w;
            }
            low[k] = sum / weight;
        }
        out.write ((const char*) low.data(), (std::streamsize) (low.size() * sizeof (float)));
        std::cout << low.size() << "\n";
    }
}
