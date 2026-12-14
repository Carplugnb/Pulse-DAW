// 실기기 시나리오 3: 곡 하나를 처음부터 끝까지 만든다 (작곡에 필요한 기능이 실제로 이어지는지).
#include "DeviceScenario.h"

namespace pd
{

void DeviceScenario::buildSong()
{
    then (500, [this] { log ("song scenario: not written yet"); });
}

} // namespace pd
