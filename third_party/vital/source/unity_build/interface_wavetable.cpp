// PocketDAW: arm64에서 x86(SSE)과 같은 소리가 나게 곱셈·덧셈을 FMA로 합치지 않는다 (-ffp-contract=off와 같다).
// 앱 전체는 -ffp-contract=fast-honor-pragmas라서 이 지시가 먹는다.
#if defined(__clang__)
 #pragma clang fp contract(off)
#endif
/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "frequency_filter_overlay.cpp"
#include "slew_limiter_overlay.cpp"
#include "wave_warp_overlay.cpp"
#include "file_source_overlay.cpp"
#include "wave_fold_overlay.cpp"
#include "phase_modifier_overlay.cpp"
#include "wave_line_source_overlay.cpp"
#include "wave_source_overlay.cpp"
#include "wave_window_overlay.cpp"
#include "wavetable_component_overlay.cpp"
#include "wavetable_component_list.cpp"
#include "wave_source_editor.cpp"
#include "phase_editor.cpp"
#include "wave_window_editor.cpp"
#include "bar_editor.cpp"
#include "wavetable_organizer.cpp"
#include "wavetable_overlay_factory.cpp"
#include "wavetable_playhead.cpp"
#include "wavetable_playhead_info.cpp"
