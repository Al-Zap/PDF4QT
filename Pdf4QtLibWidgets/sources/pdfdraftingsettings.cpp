// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfdraftingsettings.h"

#include <QCoreApplication>
#include <QSettings>
#include <QtMath>

#include <cmath>

namespace pdf
{

PDFDraftingSettings::PDFDraftingSettings() :
    QObject(nullptr)
{

}

PDFDraftingSettings* PDFDraftingSettings::getInstance()
{
    static PDFDraftingSettings instance;
    return &instance;
}

void PDFDraftingSettings::setObjectSnapEnabled(bool enabled)
{
    if (m_isObjectSnapEnabled != enabled)
    {
        m_isObjectSnapEnabled = enabled;
        Q_EMIT changed();
    }
}

void PDFDraftingSettings::setSnapModes(SnapModes modes)
{
    modes &= SnapAll;
    if (m_snapModes != modes)
    {
        m_snapModes = modes;
        Q_EMIT changed();
    }
}

void PDFDraftingSettings::setSnapMode(SnapMode mode, bool enabled)
{
    SnapModes modes = m_snapModes;
    modes.setFlag(mode, enabled);
    setSnapModes(modes);
}

void PDFDraftingSettings::setOrthoEnabled(bool enabled)
{
    if (m_isOrthoEnabled != enabled)
    {
        m_isOrthoEnabled = enabled;
        if (enabled)
        {
            m_isPolarEnabled = false;
        }
        Q_EMIT changed();
    }
}

void PDFDraftingSettings::setPolarEnabled(bool enabled)
{
    if (m_isPolarEnabled != enabled)
    {
        m_isPolarEnabled = enabled;
        if (enabled)
        {
            m_isOrthoEnabled = false;
        }
        Q_EMIT changed();
    }
}

void PDFDraftingSettings::setPolarAngle(PDFReal angle)
{
    // Only the angles dividing the right angle are used, see constrain
    PDFReal validAngle = DEFAULT_POLAR_ANGLE;
    for (const PDFReal offeredAngle : getPolarAngles())
    {
        if (qAbs(offeredAngle - angle) < 1e-6)
        {
            validAngle = offeredAngle;
            break;
        }
    }

    if (!qFuzzyCompare(m_polarAngle, validAngle))
    {
        m_polarAngle = validAngle;
        Q_EMIT changed();
    }
}

std::vector<PDFReal> PDFDraftingSettings::getPolarAngles()
{
    return { 90.0, 45.0, 30.0, 22.5, 15.0, 10.0, 5.0 };
}

QString PDFDraftingSettings::getSnapModeName(SnapMode mode)
{
    switch (mode)
    {
        case SnapEndpoint:
            return QCoreApplication::translate("pdf::PDFDraftingSettings", "Endpoint");
        case SnapIntersection:
            return QCoreApplication::translate("pdf::PDFDraftingSettings", "Intersection");
        case SnapMidpoint:
            return QCoreApplication::translate("pdf::PDFDraftingSettings", "Midpoint");
        case SnapPerpendicular:
            return QCoreApplication::translate("pdf::PDFDraftingSettings", "Perpendicular");
        case SnapNearest:
            return QCoreApplication::translate("pdf::PDFDraftingSettings", "Nearest");
        case SnapAll:
            break;
    }

    return QString();
}

std::vector<PDFDraftingSettings::SnapMode> PDFDraftingSettings::getAllSnapModes()
{
    return { SnapEndpoint, SnapIntersection, SnapMidpoint, SnapPerpendicular, SnapNearest };
}

void PDFDraftingSettings::reset()
{
    const bool isChanged = !m_isObjectSnapEnabled || m_isOrthoEnabled || m_isPolarEnabled || m_snapModes != SnapModes(SnapAll) || !qFuzzyCompare(m_polarAngle, DEFAULT_POLAR_ANGLE);

    m_isObjectSnapEnabled = true;
    m_isOrthoEnabled = false;
    m_isPolarEnabled = false;
    m_snapModes = SnapAll;
    m_polarAngle = DEFAULT_POLAR_ANGLE;

    if (isChanged)
    {
        Q_EMIT changed();
    }
}

void PDFDraftingSettings::readSettings(QSettings& settings)
{
    settings.beginGroup("Drafting");
    const bool isObjectSnapEnabled = settings.value("objectSnap", true).toBool();
    const bool isOrthoEnabled = settings.value("ortho", false).toBool();
    const bool isPolarEnabled = settings.value("polar", false).toBool() && !isOrthoEnabled;
    const SnapModes snapModes = SnapModes(settings.value("snapModes", int(SnapAll)).toInt()) & SnapAll;
    const PDFReal polarAngle = settings.value("polarAngle", DEFAULT_POLAR_ANGLE).toDouble();
    settings.endGroup();

    {
        const QSignalBlocker blocker(this);
        setObjectSnapEnabled(isObjectSnapEnabled);
        setSnapModes(snapModes);
        setOrthoEnabled(isOrthoEnabled);
        setPolarEnabled(isPolarEnabled);
        setPolarAngle(polarAngle);
    }

    Q_EMIT changed();
}

void PDFDraftingSettings::writeSettings(QSettings& settings) const
{
    settings.beginGroup("Drafting");
    settings.setValue("objectSnap", m_isObjectSnapEnabled);
    settings.setValue("ortho", m_isOrthoEnabled);
    settings.setValue("polar", m_isPolarEnabled);
    settings.setValue("snapModes", int(m_snapModes));
    settings.setValue("polarAngle", m_polarAngle);
    settings.endGroup();
}

PDFDraftingSettings::Constraint PDFDraftingSettings::constrain(const QPointF& referencePoint, const QPointF& point, PDFReal tolerance) const
{
    Constraint constraint;
    constraint.point = point;

    const QPointF vector = point - referencePoint;
    const PDFReal length = std::hypot(vector.x(), vector.y());
    if (qFuzzyIsNull(length))
    {
        return constraint;
    }

    if (m_isOrthoEnabled)
    {
        constraint.type = ConstraintType::Ortho;
        if (qAbs(vector.x()) >= qAbs(vector.y()))
        {
            constraint.point = QPointF(point.x(), referencePoint.y());
            constraint.angle = vector.x() >= 0.0 ? 0.0 : 180.0;
        }
        else
        {
            constraint.point = QPointF(referencePoint.x(), point.y());
            constraint.angle = vector.y() >= 0.0 ? 90.0 : 270.0;
        }
        return constraint;
    }

    if (m_isPolarEnabled && m_polarAngle > 0.0)
    {
        const PDFReal step = qDegreesToRadians(m_polarAngle);
        const PDFReal radians = std::round(std::atan2(vector.y(), vector.x()) / step) * step;
        const QPointF direction(std::cos(radians), std::sin(radians));
        const PDFReal distance = QPointF::dotProduct(vector, direction);
        const PDFReal offset = qAbs(vector.x() * direction.y() - vector.y() * direction.x());

        if (distance > tolerance && offset <= tolerance)
        {
            constraint.type = ConstraintType::Polar;
            constraint.point = referencePoint + direction * distance;

            // Exact coordinates for the horizontal and the vertical directions
            if (qAbs(direction.y()) < 1e-9)
            {
                constraint.point.setY(referencePoint.y());
            }
            if (qAbs(direction.x()) < 1e-9)
            {
                constraint.point.setX(referencePoint.x());
            }

            PDFReal degrees = qRadiansToDegrees(radians);
            if (degrees < 0.0)
            {
                degrees += 360.0;
            }
            constraint.angle = degrees >= 360.0 ? degrees - 360.0 : degrees;
        }
    }

    return constraint;
}

}   // namespace pdf
