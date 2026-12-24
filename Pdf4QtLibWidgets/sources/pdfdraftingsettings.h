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

#ifndef PDFDRAFTINGSETTINGS_H
#define PDFDRAFTINGSETTINGS_H

#include "pdfwidgetsglobal.h"
#include "pdfglobal.h"

#include <QObject>
#include <QPointF>

#include <vector>

class QSettings;

namespace pdf
{

/// Drafting aids of the drawing tools, as a CAD application has them: object snap
/// (F3) with its modes, ortho mode (F8, the next point is horizontal or vertical
/// from the last one) and polar tracking (F10, the next point is caught by the
/// directions at multiples of an angle). The settings are shared by all tools of
/// all documents of the application, the tools follow the \p changed signal.
///
/// Ortho mode and polar tracking exclude each other - turning one on turns the
/// other off, as in AutoCAD. A point snapped to an object is never moved by them.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFDraftingSettings : public QObject
{
    Q_OBJECT

public:
    /// Returns the settings of the application
    static PDFDraftingSettings* getInstance();

    /// Object snap modes
    enum SnapMode
    {
        SnapEndpoint = 0x01,
        SnapIntersection = 0x02,
        SnapMidpoint = 0x04,
        SnapPerpendicular = 0x08,
        SnapNearest = 0x10,
        SnapAll = SnapEndpoint | SnapIntersection | SnapMidpoint | SnapPerpendicular | SnapNearest
    };
    Q_DECLARE_FLAGS(SnapModes, SnapMode)

    bool isObjectSnapEnabled() const { return m_isObjectSnapEnabled; }
    void setObjectSnapEnabled(bool enabled);

    SnapModes getSnapModes() const { return m_snapModes; }
    void setSnapModes(SnapModes modes);
    void setSnapMode(SnapMode mode, bool enabled);

    bool isOrthoEnabled() const { return m_isOrthoEnabled; }
    void setOrthoEnabled(bool enabled);

    bool isPolarEnabled() const { return m_isPolarEnabled; }
    void setPolarEnabled(bool enabled);

    /// Returns the angle of the polar tracking in degrees (the directions are its multiples)
    PDFReal getPolarAngle() const { return m_polarAngle; }
    void setPolarAngle(PDFReal angle);

    /// Returns the angles offered for the polar tracking
    static std::vector<PDFReal> getPolarAngles();

    /// Returns the name of the snap mode shown to the user
    static QString getSnapModeName(SnapMode mode);

    /// Returns all snap modes in the order of their priority
    static std::vector<SnapMode> getAllSnapModes();

    /// Sets the default values (object snap on with all modes, ortho and polar off, 45 degrees)
    void reset();

    void readSettings(QSettings& settings);
    void writeSettings(QSettings& settings) const;

    enum class ConstraintType
    {
        None,
        Ortho,
        Polar
    };

    struct Constraint
    {
        ConstraintType type = ConstraintType::None;
        QPointF point;          ///< Constrained point
        PDFReal angle = 0.0;    ///< Direction from the reference point in degrees (in the coordinates of the points)

        bool isValid() const { return type != ConstraintType::None; }
    };

    /// Applies the ortho mode or the polar tracking to the point. In the ortho mode
    /// the point is moved onto the horizontal or the vertical line going through the
    /// reference point, whichever is nearer. With the polar tracking the point is moved
    /// onto the nearest direction at a multiple of the polar angle, if the point lies
    /// within the tolerance from it; otherwise the point is not constrained. The polar
    /// angles divide the right angle, so the result is the same in the page coordinates
    /// of a rotated page and on the screen.
    /// \param referencePoint Last picked point
    /// \param point Point under the cursor
    /// \param tolerance Distance, from which a polar direction catches the point
    Constraint constrain(const QPointF& referencePoint, const QPointF& point, PDFReal tolerance) const;

signals:
    void changed();

private:
    explicit PDFDraftingSettings();

    static constexpr PDFReal DEFAULT_POLAR_ANGLE = 45.0;

    bool m_isObjectSnapEnabled = true;
    bool m_isOrthoEnabled = false;
    bool m_isPolarEnabled = false;
    SnapModes m_snapModes = SnapAll;
    PDFReal m_polarAngle = DEFAULT_POLAR_ANGLE;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFDraftingSettings::SnapModes)

}   // namespace pdf

#endif // PDFDRAFTINGSETTINGS_H
