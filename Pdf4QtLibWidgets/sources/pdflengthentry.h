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

#ifndef PDFLENGTHENTRY_H
#define PDFLENGTHENTRY_H

#include "pdfwidgetsglobal.h"
#include "pdfpage.h"

#include <QPointF>
#include <QString>

#include <functional>
#include <optional>

class QKeyEvent;

namespace pdf
{

/// Length and angle of the next point typed by the user while a line, a polyline
/// or a polygon is being drawn ("sketch to scale"). The user types a length in the
/// real units of the drawing (120', 12'-6", 35.5, 10 m), optionally Tab and an angle
/// in degrees (counterclockwise from the right direction of the screen), and Enter
/// places the next point at the scale of the sheet. Without an angle, the point is
/// placed in the direction of the cursor. The direction can be locked to multiples
/// of 45 degrees (Shift in the tools).
///
/// The class holds only the typed texts and computes the next point, the tools feed
/// it the key events and the points.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFLengthEntry
{
public:
    /// Scale of the sheet at a place: count of the units of the length, which
    /// correspond to a unit of the default user space of the page (the UserUnit
    /// of the page included), and the label of the unit ("ft", "m", ...)
    struct Scale
    {
        PDFReal unitsPerPagePoint = 0.0;
        QString unit;

        bool isValid() const { return unitsPerPagePoint > 0.0; }
    };

    using ScaleProvider = std::function<Scale(PDFInteger, const QPointF&)>;

    enum class KeyResult
    {
        Ignored,    ///< The key does not belong to the entry
        Edited,     ///< The typed text was changed
        Commit      ///< Enter was pressed with a typed text, the point should be placed
    };

    /// Sets the function, which returns the scale of the sheet at the given place
    void setScaleProvider(ScaleProvider scaleProvider) { m_scaleProvider = std::move(scaleProvider); }

    /// Returns the scale of the sheet at the place (an invalid scale, if it is not known)
    Scale getScale(PDFInteger pageIndex, const QPointF& point) const { return m_scaleProvider ? m_scaleProvider(pageIndex, point) : Scale(); }

    /// Enables the angle field (it is disabled for the lines with a fixed direction)
    void setAngleEnabled(bool angleEnabled);
    bool isAngleEnabled() const { return m_isAngleEnabled; }

    /// Returns true, if nothing is typed
    bool isEmpty() const { return m_lengthText.isEmpty() && m_angleText.isEmpty(); }
    bool isAngleFieldActive() const { return m_isAngleFieldActive; }
    const QString& getLengthText() const { return m_lengthText; }
    const QString& getAngleText() const { return m_angleText; }

    /// Sets the typed texts, as if the user typed them
    void setTexts(const QString& lengthText, const QString& angleText);

    /// Clears the typed texts
    void clear();

    /// Returns true, if the key would be used by the entry (the tool should
    /// then accept the shortcut override event, so the key is not a shortcut)
    bool isKeyUsed(const QKeyEvent* event) const;

    /// Processes the key. The event is accepted, if the key was used.
    KeyResult keyPressEvent(QKeyEvent* event);

    /// Returns true, if the typed texts can be used (the length is a valid length,
    /// the angle a valid number, and the scale of the sheet is known)
    /// \param pageIndex Page
    /// \param lastPoint Last picked point in the page coordinates
    bool isValid(PDFInteger pageIndex, const QPointF& lastPoint) const;

    /// Returns the next point. A typed angle (or the direction of the cursor, locked to
    /// the multiples of 45 degrees, if requested) gives the direction, the typed length
    /// the distance. Without a typed length, the cursor is projected onto the direction.
    /// \param pageIndex Page
    /// \param lastPoint Last picked point in the page coordinates
    /// \param cursorPoint Point under the cursor in the page coordinates
    /// \param rotation Rotation of the page on the screen (rotation of the page and of the view)
    /// \param isAngleLocked Direction of the cursor is locked to the multiples of 45 degrees
    QPointF getNextPoint(PDFInteger pageIndex, const QPointF& lastPoint, const QPointF& cursorPoint, PageRotation rotation, bool isAngleLocked) const;

    /// Returns the typed texts for the label next to the cursor, for example
    /// "Length: 120'_  Angle: 45°" (the underscore is the caret of the active field)
    QString getText() const;

    /// Returns the help text describing, what can be typed
    static QString getHelpText(bool isAngleEnabled);

    /// Parses a typed length. A number without a unit is in the default unit, the units
    /// ' " ft in yd mi mm cm m km pt can be typed and combined (12'-6 1/2", 12' 6, 3 ft 6 in).
    /// Returns the length in the default unit, or nothing, if the text is not a length or
    /// the default unit is unknown and other unit was typed.
    /// \param text Typed text
    /// \param defaultUnit Label of the default unit ("ft", "m", ...)
    static std::optional<PDFReal> parseLength(const QString& text, const QString& defaultUnit);

    /// Parses a typed angle in degrees (the degree sign is allowed)
    static std::optional<PDFReal> parseAngle(const QString& text);

    /// Returns count of the points (1/72 in) in the unit with the given label,
    /// or zero, if the unit is not known
    static PDFReal getPointsPerUnit(const QString& unit);

    /// Converts a vector in the page coordinates to the vector on the screen (y axis down)
    static QPointF mapPageToScreen(const QPointF& vector, PageRotation rotation);

    /// Converts a vector on the screen (y axis down) to the vector in the page coordinates
    static QPointF mapScreenToPage(const QPointF& vector, PageRotation rotation);

    /// Returns the point moved, so the direction from the reference point is a multiple
    /// of the step on the screen. The distance of the point projected onto the direction is kept.
    static QPointF lockAngle(const QPointF& referencePoint, const QPointF& point, PageRotation rotation, PDFReal stepDegrees = 45.0);

private:
    /// Returns the length typed for the page in the page units, or nothing
    std::optional<PDFReal> getPageLength(PDFInteger pageIndex, const QPointF& lastPoint) const;

    ScaleProvider m_scaleProvider;
    QString m_lengthText;
    QString m_angleText;
    bool m_isAngleFieldActive = false;
    bool m_isAngleEnabled = true;
};

}   // namespace pdf

#endif // PDFLENGTHENTRY_H
