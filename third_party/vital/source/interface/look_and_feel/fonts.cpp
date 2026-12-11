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

#include "fonts.h"

Fonts::Fonts() :
    proportional_regular_(Typeface::createSystemTypefaceFor(
        VitalBinaryData::LatoRegular_ttf, VitalBinaryData::LatoRegular_ttfSize)),
    proportional_light_(Typeface::createSystemTypefaceFor(
        VitalBinaryData::LatoLight_ttf, VitalBinaryData::LatoLight_ttfSize)),
    proportional_title_(Typeface::createSystemTypefaceFor(
        VitalBinaryData::MontserratLight_otf, VitalBinaryData::MontserratLight_otfSize)),
    proportional_title_regular_(Typeface::createSystemTypefaceFor(
        VitalBinaryData::MontserratRegular_ttf, VitalBinaryData::MontserratRegular_ttfSize)),
    monospace_(Typeface::createSystemTypefaceFor(
        VitalBinaryData::DroidSansMono_ttf, VitalBinaryData::DroidSansMono_ttfSize)) {

}
