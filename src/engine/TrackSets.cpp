#include "TrackSets.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/OwnProcessor.h"

namespace pd::sets
{

const std::vector<Set>& all()
{
    static const std::vector<Set> list {
        // ---- 목소리 ----
        { "목소리", "보컬 · 팝", "또렷하게 · 고르게 · 치찰음 정리", { { "pulse-eq", "보컬 · 또렷하게" }, { "pulse-comp", "보컬 · 고르게" }, { "pulse-comp", "치찰음 누르기" } }, 0.20f, 0.10f },
        { "목소리", "보컬 · 발라드", "부드럽게 붙잡고 긴 울림", { { "pulse-eq", "보컬 · 답답함 걷기" }, { "pulse-comp", "보컬 · 부드럽게 붙잡기" }, { "pulse-comp", "치찰음 누르기" } }, 0.30f, 0.12f },
        { "목소리", "보컬 · 바짝 앞으로", "단단하고 가까운 소리", { { "pulse-eq", "랩 · 앞으로" }, { "pulse-comp", "보컬 · 바짝 앞으로" }, { "pulse-comp", "치찰음 누르기" }, { "pulse-delay", "보컬 · 짧게 두 겹", { { "mix", 0.12f } } } }, 0.08f, 0.0f },
        { "목소리", "랩", "단단하고 두껍게", { { "pulse-eq", "랩 · 앞으로" }, { "pulse-comp", "랩 · 단단하게" }, { "pulse-drive", "보컬 · 두껍게", { { "mix", 0.35f } } }, { "pulse-comp", "치찰음 누르기" } }, 0.05f, 0.06f },
        { "목소리", "보컬로이드", "쏘는 소리는 누르고 통통 튀는 메아리", { { "pulse-eq", "보컬로이드 · 부드럽게" }, { "pulse-comp", "보컬로이드 · 고르게" }, { "pulse-delay", "보컬로이드 · 통통", { { "mix", 0.12f } } } }, 0.20f, 0.0f },
        { "목소리", "뒤에서 받쳐 주는 목소리", "얇고 넓게, 멀리", { { "pulse-eq", "패드 · 노래에 자리 내주기", { { "b1_freq", 200 } } }, { "pulse-comp", "보컬 · 고르게" }, { "pulse-motion", "보컬 · 살짝 두껍게" } }, 0.35f, 0.0f },
        { "목소리", "강한 음정 보정", "또박또박 붙는 음, 튀는 메아리", { { "pulse-tune", "" }, { "pulse-eq", "보컬 · 밝게, 치찰음은 눌러서" }, { "pulse-comp", "보컬 · 바짝 앞으로" }, { "pulse-delay", "좌우로 튀기 · 8분", { { "mix", 0.12f } } } }, 0.18f, 0.0f },

        // ---- 드럼 ----
        { "드럼", "드럼 전체 · 단단하게", "한 덩어리로 붙이고 또렷하게", { { "pulse-eq", "드럼 전체 · 또렷하게" }, { "pulse-comp", "드럼 · 한 덩어리" }, { "pulse-drive", "드럼 · 눌러 터지게", { { "mix", 0.25f } } } }, 0.06f, 0.0f },
        { "드럼", "드럼 전체 · 크게 터지게", "세게 누른 소리를 섞어서", { { "pulse-comp", "드럼 · 방이 터지게 (섞어서)" }, { "pulse-eq", "드럼 전체 · 또렷하게" }, { "pulse-comp", "드럼 · 한 덩어리" } }, 0.10f, 0.0f },
        { "드럼", "드럼 전체 · 로파이", "낡은 샘플러 소리", { { "pulse-drive", "드럼 · 낡은 샘플러" }, { "pulse-eq", "어두운 쪽으로 기울이기" }, { "pulse-comp", "드럼 · 한 덩어리" } }, 0.05f, 0.0f },
        { "드럼", "킥", "묵직하고 딱 맞게", { { "pulse-eq", "킥 · 묵직하고 딱 맞게" }, { "pulse-comp", "킥 · 때리는 맛" } } },
        { "드럼", "스네어", "몸통과 딱 소리, 짧은 울림", { { "pulse-eq", "스네어 · 몸통과 딱" }, { "pulse-comp", "스네어 · 딱" } }, 0.14f, 0.0f },
        { "드럼", "하이햇 · 심벌", "아래를 걷어 깨끗하게", { { "pulse-eq", "하이햇 · 깨끗하게" } }, 0.04f, 0.0f },

        // ---- 베이스 ----
        { "베이스", "베이스 · 단단하게", "고르게 누르고 위만 살짝 거칠게", { { "pulse-eq", "베이스 · 작은 스피커에서도" }, { "pulse-comp", "베이스 · 고르게" }, { "pulse-drive", "베이스 · 위만 거칠게", { { "mix", 0.35f } } } } },
        { "베이스", "베이스 · 앰프", "앰프를 지난 따뜻한 소리", { { "pulse-comp", "베이스 · 손맛은 살려서" }, { "pulse-drive", "베이스 · 앰프" } } },
        { "베이스", "808 · 서브", "휴대폰 스피커에서도 들리게", { { "pulse-drive", "808 · 작은 스피커에서도" }, { "pulse-eq", "베이스 · 작은 스피커에서도", { { "b2_gain", 0 } } } } },

        // ---- 기타 ----
        { "기타", "일렉기타 · 맑게", "맑은 앰프와 넓은 코러스", { { "pulse-comp", "통기타 · 반짝" }, { "pulse-drive", "일렉기타 · 맑은 앰프" }, { "pulse-motion", "코러스 · 넓게", { { "mix", 0.35f } } } }, 0.18f, 0.08f },
        { "기타", "일렉기타 · 펑키", "짧게 끊어 치는 리듬", { { "pulse-comp", "통기타 · 반짝" }, { "pulse-drive", "일렉기타 · 맑은 앰프" }, { "pulse-motion", "페이저 · 펑키 기타", { { "mix", 0.5f } } } }, 0.08f, 0.0f },
        { "기타", "일렉기타 · 크런치 리듬", "살짝 갈라지는 앰프", { { "pulse-drive", "일렉기타 · 크런치" }, { "pulse-eq", "일렉기타 · 뒤에 앉히기" } }, 0.08f, 0.0f },
        { "기타", "일렉기타 · 솔로", "길게 늘어지는 센 앰프와 메아리", { { "pulse-comp", "일렉기타 · 길게 늘어지게" }, { "pulse-drive", "일렉기타 · 센 앰프" }, { "pulse-delay", "점 8분 · 기본", { { "mix", 0.18f } } } }, 0.22f, 0.0f },
        { "기타", "일렉기타 · 하늘", "번지는 메아리와 긴 울림", { { "pulse-drive", "일렉기타 · 맑은 앰프" }, { "pulse-delay", "기타 · 하늘", { { "mix", 0.35f } } }, { "pulse-reverb", "신스 패드 · 끝없는 하늘", { { "mix", 0.3f } } } } },
        { "기타", "통기타", "손끝이 보이게", { { "pulse-eq", "통기타 · 손끝이 보이게" }, { "pulse-comp", "통기타 · 반짝" } }, 0.16f, 0.0f },

        // ---- 건반 · 신스 ----
        { "건반 · 신스", "피아노 · 맑게", "뭉친 데를 걷고 살짝만 고르게", { { "pulse-eq", "피아노 · 맑게" }, { "pulse-comp", "피아노 · 살짝" } }, 0.18f, 0.0f },
        { "건반 · 신스", "패드 · 넓게 뒤로", "노래에 자리를 내주는 넓은 소리", { { "pulse-eq", "패드 · 노래에 자리 내주기" }, { "pulse-motion", "코러스 · 넓게", { { "mix", 0.45f } } } }, 0.30f, 0.0f },
        { "건반 · 신스", "패드 · 박자에 맞춰 펌핑", "킥 자리마다 비켜 주기", { { "pulse-eq", "패드 · 노래에 자리 내주기" }, { "pulse-shape", "펌핑 · 킥에 비켜 주기" } }, 0.20f, 0.0f },
        { "건반 · 신스", "리드 신스 · 앞으로", "넓은 메아리와 함께", { { "pulse-eq", "리드 신스 · 앞으로" }, { "pulse-delay", "신스 · 넓은 16분", { { "mix", 0.14f } } } }, 0.14f, 0.0f },
        { "건반 · 신스", "스탭 · 하우스", "어둡게 튀는 메아리", { { "pulse-eq", "패드 · 노래에 자리 내주기" }, { "pulse-drive", "살짝 따뜻하게" }, { "pulse-delay", "하우스 · 스탭", { { "mix", 0.22f } } } }, 0.16f, 0.0f },
        { "건반 · 신스", "오르간", "도는 스피커와 진공관", { { "pulse-drive", "살짝 따뜻하게" }, { "pulse-motion", "오르간 · 천천히 도는 스피커" } }, 0.12f, 0.0f },
        { "건반 · 신스", "현악 · 부드럽게", "공기를 더하고 큰 홀에", { { "pulse-eq", "현악 · 부드러운 공기" } }, 0.35f, 0.0f },

        // ---- 특별한 소리 ----
        { "특별한 소리", "전화기 너머", "가운데만 남긴 소리", { { "pulse-eq", "전화기" }, { "pulse-drive", "보컬 · 두껍게", { { "mix", 1 }, { "amount", 0.45f } } } } },
        { "특별한 소리", "낡은 테이프", "흔들리고 바랜 소리", { { "pulse-drive", "신스 · 테이프에 담은 듯" }, { "pulse-motion", "비브라토 · 낡은 테이프" }, { "pulse-eq", "어두운 쪽으로 기울이기" } } },
        { "특별한 소리", "옆방에서 들리게", "벽 너머의 음악", { { "pulse-eq", "옆방에서 들리게" }, { "pulse-reverb", "로파이 · 낡은 복도", { { "mix", 0.35f } } } } },
        { "특별한 소리", "물속", "먹먹하고 일렁이게", { { "pulse-eq", "물속" }, { "pulse-motion", "코러스 · 80년대 건반" }, { "pulse-reverb", "동굴", { { "mix", 0.3f } } } } },
        { "특별한 소리", "거꾸로 피어나기", "거꾸로 메아리와 긴 하늘", { { "pulse-delay", "거꾸로 · 1박", { { "mix", 0.4f } } }, { "pulse-reverb", "신스 패드 · 끝없는 하늘", { { "mix", 0.4f } } } } },
        { "특별한 소리", "점점 차오르기", "네 마디 동안 열리는 필터", { { "pulse-shape", "점점 차오르기 · 4마디" } } },
    };
    return list;
}

bool apply (Session& session, te::AudioTrack& track, const Set& set)
{
    auto ok = true;
    session.batch ("Track set", [&]
    {
        for (auto* old : session.effectsOf (track))
            session.removePlugin (*old);
        for (const auto& step : set.steps)
        {
            const auto* info = findBuiltIn (step.plugin);
            auto* made = info != nullptr ? session.addEffectPlugin (track, describe (*info)) : nullptr;
            auto* own = innerOf<own::Processor> (made);
            if (own == nullptr)
            {
                ok = false;
                continue;
            }
            session.changePlugin (*made, "Track set", [&]
            {
                if (const auto i = own->indexOfPreset (juce::String::fromUTF8 (step.preset)); i >= 0)
                    session.setProgram (*made, i);
                for (const auto& [id, value] : step.values)
                    own->set (id, value);
            });
        }
        if (! session.busOfTrack (track))
        {
            session.setBusSend (track, Session::Bus::reverb, set.room, false);
            session.setBusSend (track, Session::Bus::delay, set.echo, false);
        }
    });
    return ok;
}

} // namespace pd::sets
