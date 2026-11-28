#ifndef SETTINGS_H
#define SETTINGS_H

#include <QString>
#include <QPalette>
#include "globals.h"

namespace settings
{
//constexpr int cutoff{ 50 };

constexpr int weightFunctionsSize{ 3 };

const QString uniformWeightFunctionName{ "Uniform" };

const QStringList weightFunctionNames{ "Product Simplicity",
                                       "Product Complexity",
                                       uniformWeightFunctionName };

const QString customWeightFuncName{ "Arbitrary" };

constexpr auto attenuationMidpoint{ 50.L };

constexpr int precision{ 4 };

constexpr int maxTableSize{ 1024 };

constexpr int precisionMax{ globals::longDoubleLimit < 15 ? globals::longDoubleLimit
                                                          : 15 };

const long double epsilon{ std::pow(10.L, - static_cast<long double>(precisionMax)) };

constexpr long double attenuationScaling{ 10 };

static long double makeExponent(const long double attenuation)
{
    return std::pow(attenuationScaling, 1 - (attenuation / attenuationMidpoint));
}

constexpr long double cutoffValueCurveExponent{ 20 };

const QString customScaleSpaceName{ "Custom..." };

const QStringList scaleSpaceNames{ "5edo",
                                   "7edo",
                                   "12edo",
                                   "15edo",
                                   "17edo",
                                   "19edo",
                                   "22edo",
                                   "31edo",
                                   "13edt",
                                   customScaleSpaceName };

const QString scaleSpaceName{ scaleSpaceNames[2] };

const QColor highlight{255, 128, 0};
}

enum class DisplayMode
{
    ratio = 0,
    cents = 1
};

enum class IntervalMode
{
    size = 0,
    weight = 1
};

enum class WeightMode
{
    Deterministic = 0,
    Arbitrary = 1
};

#endif // SETTINGS_H
