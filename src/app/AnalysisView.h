// What a window of the project's analyses (impedance, voltammetry) can do
// beside being a widget: give its choices and take them back, so that the
// analysis lives in the project and not only while its window is open.
#pragma once

#include <QJsonObject>

class AnalysisView {
public:
    virtual ~AnalysisView() = default;
    virtual QJsonObject state() = 0;
    virtual void restore(const QJsonObject& s) = 0;
};
