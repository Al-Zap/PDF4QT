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

#include "pdflengthentry.h"
#include "pdfutils.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QtMath>

#include <cmath>
#include <vector>

namespace pdf
{

/// Part of a typed length - a number with its unit (12', 6 1/2")
struct PDFLengthEntryPart
{
    PDFReal value = 0.0;
    QString unit;
};

void PDFLengthEntry::setAngleEnabled(bool angleEnabled)
{
    m_isAngleEnabled = angleEnabled;

    if (!m_isAngleEnabled)
    {
        m_angleText.clear();
        m_isAngleFieldActive = false;
    }
}

void PDFLengthEntry::setTexts(const QString& lengthText, const QString& angleText)
{
    m_lengthText = lengthText;
    m_angleText = m_isAngleEnabled ? angleText : QString();
    m_isAngleFieldActive = !m_angleText.isEmpty();
}

void PDFLengthEntry::clear()
{
    m_lengthText.clear();
    m_angleText.clear();
    m_isAngleFieldActive = false;
}

bool PDFLengthEntry::isKeyUsed(const QKeyEvent* event) const
{
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
    {
        return false;
    }

    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            return !isEmpty();

        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            return m_isAngleEnabled;

        default:
            break;
    }

    const QString text = event->text();
    if (text.size() != 1)
    {
        return false;
    }

    const QChar character = text.front();
    if (m_isAngleEnabled && (character == '<' || character == '@'))
    {
        return true;
    }

    if (m_isAngleFieldActive)
    {
        return character.isDigit() || character == '.' || character == ',' || character == '-' || character == QChar(0x00B0);
    }

    if (m_lengthText.isEmpty())
    {
        // Only a number starts the length, other keys stay for the tool (C hides the cross, ...)
        return character.isDigit() || character == '.';
    }

    static const QString otherCharacters = QStringLiteral("., '\"-/") + QChar(0x2032) + QChar(0x2033);
    return character.isDigit() || (character.isLetter() && character.unicode() < 128) || otherCharacters.contains(character);
}

PDFLengthEntry::KeyResult PDFLengthEntry::keyPressEvent(QKeyEvent* event)
{
    if (!isKeyUsed(event))
    {
        return KeyResult::Ignored;
    }

    event->accept();

    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            return KeyResult::Commit;

        case Qt::Key_Escape:
            clear();
            return KeyResult::Edited;

        case Qt::Key_Backspace:
        {
            QString& text = m_isAngleFieldActive ? m_angleText : m_lengthText;
            if (!text.isEmpty())
            {
                text.chop(1);
            }
            else
            {
                m_isAngleFieldActive = false;
            }
            return KeyResult::Edited;
        }

        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            m_isAngleFieldActive = !m_isAngleFieldActive;
            return KeyResult::Edited;

        default:
            break;
    }

    const QChar character = event->text().front();
    if (character == '<' || character == '@')
    {
        m_isAngleFieldActive = true;
    }
    else if (m_isAngleFieldActive)
    {
        m_angleText += character;
    }
    else
    {
        m_lengthText += character;
    }

    return KeyResult::Edited;
}

std::optional<PDFReal> PDFLengthEntry::getPageLength(PDFInteger pageIndex, const QPointF& lastPoint) const
{
    if (m_lengthText.trimmed().isEmpty() || !m_scaleProvider)
    {
        return std::nullopt;
    }

    const Scale scale = m_scaleProvider(pageIndex, lastPoint);
    if (!scale.isValid())
    {
        return std::nullopt;
    }

    const std::optional<PDFReal> length = parseLength(m_lengthText, scale.unit);
    if (!length || *length <= 0.0)
    {
        return std::nullopt;
    }

    return *length / scale.unitsPerPagePoint;
}

bool PDFLengthEntry::isValid(PDFInteger pageIndex, const QPointF& lastPoint) const
{
    if (isEmpty())
    {
        return false;
    }

    if (!m_lengthText.trimmed().isEmpty() && !getPageLength(pageIndex, lastPoint))
    {
        return false;
    }

    if (!m_angleText.trimmed().isEmpty() && !parseAngle(m_angleText))
    {
        return false;
    }

    return true;
}

QPointF PDFLengthEntry::getNextPoint(PDFInteger pageIndex, const QPointF& lastPoint, const QPointF& cursorPoint, PageRotation rotation, bool isAngleLocked) const
{
    const QPointF screenVector = mapPageToScreen(cursorPoint - lastPoint, rotation);
    const std::optional<PDFReal> angle = (m_isAngleEnabled && !m_angleText.trimmed().isEmpty()) ? parseAngle(m_angleText) : std::nullopt;

    // Direction on the screen (the y axis points downwards, angles are counterclockwise)
    QPointF screenDirection(1.0, 0.0);
    bool isDirectionFixed = false;
    if (angle)
    {
        const PDFReal radians = qDegreesToRadians(*angle);
        screenDirection = QPointF(std::cos(radians), -std::sin(radians));
        isDirectionFixed = true;
    }
    else
    {
        const PDFReal length = std::hypot(screenVector.x(), screenVector.y());
        if (length > 0.0)
        {
            screenDirection = screenVector / length;
        }

        if (isAngleLocked)
        {
            const PDFReal step = qDegreesToRadians(45.0);
            const PDFReal radians = std::round(std::atan2(-screenDirection.y(), screenDirection.x()) / step) * step;
            screenDirection = QPointF(std::cos(radians), -std::sin(radians));
            isDirectionFixed = true;
        }
    }

    const QPointF pageDirection = mapScreenToPage(screenDirection, rotation);
    if (const std::optional<PDFReal> length = getPageLength(pageIndex, lastPoint))
    {
        return lastPoint + pageDirection * *length;
    }

    if (isDirectionFixed)
    {
        // The cursor gives the distance along the fixed direction
        const QPointF vector = cursorPoint - lastPoint;
        const PDFReal distance = qMax(QPointF::dotProduct(vector, pageDirection), 0.0);
        return lastPoint + pageDirection * distance;
    }

    return cursorPoint;
}

QString PDFLengthEntry::getText() const
{
    const QString caret = QStringLiteral("_");
    QString text = QCoreApplication::translate("pdf::PDFLengthEntry", "Length: %1").arg(m_lengthText + (m_isAngleFieldActive ? QString() : caret));

    if (m_isAngleEnabled && (m_isAngleFieldActive || !m_angleText.isEmpty()))
    {
        text += QStringLiteral("   ");
        text += QCoreApplication::translate("pdf::PDFLengthEntry", "Angle: %1").arg(m_angleText + (m_isAngleFieldActive ? caret : QString(QChar(0x00B0))));
    }

    return text;
}

QString PDFLengthEntry::getHelpText(bool isAngleEnabled)
{
    if (isAngleEnabled)
    {
        return QCoreApplication::translate("pdf::PDFLengthEntry", "Type a length (120', 12'-6\", 35.5), Tab and an angle, Enter places the point. Shift locks to 45 degrees.");
    }

    return QCoreApplication::translate("pdf::PDFLengthEntry", "Type a length (120', 12'-6\", 35.5), Enter places the point.");
}

PDFReal PDFLengthEntry::getPointsPerUnit(const QString& unit)
{
    QString normalized = unit.trimmed().toLower();
    normalized.remove(QChar('.'));

    if (normalized == "pt" || normalized == "point" || normalized == "points")
    {
        return 1.0;
    }
    if (normalized == "in" || normalized == "inch" || normalized == "inches" || normalized == "\"" || normalized == QString(QChar(0x2033)))
    {
        return 72.0;
    }
    if (normalized == "ft" || normalized == "feet" || normalized == "foot" || normalized == "'" || normalized == QString(QChar(0x2032)) ||
        normalized == "ftin" || normalized == "ft-in")
    {
        return 72.0 * 12.0;
    }
    if (normalized == "yd" || normalized == "yds" || normalized == "yard" || normalized == "yards")
    {
        return 72.0 * 36.0;
    }
    if (normalized == "mi" || normalized == "mile" || normalized == "miles")
    {
        return 72.0 * 63360.0;
    }
    if (normalized == "mm" || normalized.startsWith("millimet"))
    {
        return 72.0 / 25.4;
    }
    if (normalized == "cm" || normalized.startsWith("centimet"))
    {
        return 720.0 / 25.4;
    }
    if (normalized == "m" || normalized == "meter" || normalized == "meters" || normalized == "metre" || normalized == "metres")
    {
        return 72000.0 / 25.4;
    }
    if (normalized == "km" || normalized.startsWith("kilomet"))
    {
        return 72000000.0 / 25.4;
    }

    return 0.0;
}

std::optional<PDFReal> PDFLengthEntry::parseLength(const QString& text, const QString& defaultUnit)
{
    // The last part: commas of thousands (1,250 and 12,345.5), then a decimal point or comma
    static const QRegularExpression numberExpression(QStringLiteral("(\\d+)\\s+(\\d+)/(\\d+)|(\\d+)/(\\d+)|([1-9]\\d{0,2}(?:,\\d{3})+(?:\\.\\d*)?(?![\\d,])|\\d+(?:[.,]\\d*)?|[.,]\\d+)"));
    static const QRegularExpression unitExpression(QStringLiteral("\\s*('|\"|") + QChar(0x2032) + QStringLiteral("|") + QChar(0x2033) + QStringLiteral("|(?:feet|foot|ft|inches|inch|in|yards|yard|yds|yd|miles|mile|mi|"
                                                                     "millimet(?:er|re)s?|centimet(?:er|re)s?|kilomet(?:er|re)s?|met(?:er|re)s?|mm|cm|km|m|pt)(?![A-Za-z]))"),
                                                   QRegularExpression::CaseInsensitiveOption);

    std::vector<PDFLengthEntryPart> parts;
    const QString trimmed = text.trimmed();
    qsizetype position = 0;

    auto skipSpaces = [&]()
    {
        while (position < trimmed.size() && trimmed[position].isSpace())
        {
            ++position;
        }
    };

    while (true)
    {
        skipSpaces();
        if (position >= trimmed.size())
        {
            break;
        }

        // Dash separates the feet and the inches (12'-6")
        if (!parts.empty() && !parts.back().unit.isEmpty() && trimmed[position] == '-')
        {
            ++position;
            skipSpaces();
        }

        const QRegularExpressionMatch numberMatch = numberExpression.match(trimmed, position, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!numberMatch.hasMatch())
        {
            return std::nullopt;
        }
        position = numberMatch.capturedEnd();

        // 1,250' is 1250 feet, 35,5 is 35.5
        auto toNumber = [](QString number)
        {
            if (number.startsWith(QChar('.')) || number.startsWith(QChar(',')))
            {
                number.prepend(QChar('0'));
            }
            if (number.endsWith(QChar(',')))
            {
                number.chop(1);
            }

            PDFReal value = 0.0;
            if (!PDFStringUtils::parseNumber(number, value))
            {
                value = number.replace(QChar(','), QChar('.')).toDouble();
            }
            return value;
        };

        PDFLengthEntryPart part;
        if (numberMatch.hasCaptured(1))
        {
            const PDFReal denominator = numberMatch.captured(3).toDouble();
            if (denominator <= 0.0)
            {
                return std::nullopt;
            }
            part.value = numberMatch.captured(1).toDouble() + numberMatch.captured(2).toDouble() / denominator;
        }
        else if (numberMatch.hasCaptured(4))
        {
            const PDFReal denominator = numberMatch.captured(5).toDouble();
            if (denominator <= 0.0)
            {
                return std::nullopt;
            }
            part.value = numberMatch.captured(4).toDouble() / denominator;
        }
        else
        {
            part.value = toNumber(numberMatch.captured(6));
        }

        const QRegularExpressionMatch unitMatch = unitExpression.match(trimmed, position, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (unitMatch.hasMatch())
        {
            part.unit = unitMatch.captured(1);
            position = unitMatch.capturedEnd();
        }

        parts.push_back(part);
    }

    if (parts.empty())
    {
        return std::nullopt;
    }

    // A single number without a unit is in the default unit
    if (parts.size() == 1 && parts.front().unit.isEmpty())
    {
        return parts.front().value;
    }

    const PDFReal defaultPointsPerUnit = getPointsPerUnit(defaultUnit);
    if (defaultPointsPerUnit <= 0.0)
    {
        // Unknown unit of the drawing, only the same unit can be typed
        if (parts.size() == 1 && parts.front().unit.compare(defaultUnit.trimmed(), Qt::CaseInsensitive) == 0)
        {
            return parts.front().value;
        }
        return std::nullopt;
    }

    PDFReal points = 0.0;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        PDFReal pointsPerUnit = 0.0;
        if (!parts[i].unit.isEmpty())
        {
            pointsPerUnit = getPointsPerUnit(parts[i].unit);
        }
        else if (i > 0 && getPointsPerUnit(parts[i - 1].unit) == getPointsPerUnit(QStringLiteral("ft")))
        {
            // Inches after the feet (12' 6)
            pointsPerUnit = getPointsPerUnit(QStringLiteral("in"));
        }

        if (pointsPerUnit <= 0.0)
        {
            return std::nullopt;
        }

        points += parts[i].value * pointsPerUnit;
    }

    return points / defaultPointsPerUnit;
}

std::optional<PDFReal> PDFLengthEntry::parseAngle(const QString& text)
{
    QString normalized = text.trimmed();
    normalized.remove(QChar(0x00B0));
    normalized.replace(QChar(','), QChar('.'));

    bool isValid = false;
    const PDFReal angle = normalized.toDouble(&isValid);
    if (!isValid || !std::isfinite(angle))
    {
        return std::nullopt;
    }

    return angle;
}

QPointF PDFLengthEntry::mapPageToScreen(const QPointF& vector, PageRotation rotation)
{
    // Rotation of the page is clockwise on the screen
    switch (rotation)
    {
        case PageRotation::None:
            return QPointF(vector.x(), -vector.y());
        case PageRotation::Rotate90:
            return QPointF(vector.y(), vector.x());
        case PageRotation::Rotate180:
            return QPointF(-vector.x(), vector.y());
        case PageRotation::Rotate270:
            return QPointF(-vector.y(), -vector.x());
    }

    return QPointF(vector.x(), -vector.y());
}

QPointF PDFLengthEntry::mapScreenToPage(const QPointF& vector, PageRotation rotation)
{
    switch (rotation)
    {
        case PageRotation::None:
            return QPointF(vector.x(), -vector.y());
        case PageRotation::Rotate90:
            return QPointF(vector.y(), vector.x());
        case PageRotation::Rotate180:
            return QPointF(-vector.x(), vector.y());
        case PageRotation::Rotate270:
            return QPointF(-vector.y(), -vector.x());
    }

    return QPointF(vector.x(), -vector.y());
}

QPointF PDFLengthEntry::lockAngle(const QPointF& referencePoint, const QPointF& point, PageRotation rotation, PDFReal stepDegrees)
{
    const QPointF vector = point - referencePoint;
    const QPointF screenVector = mapPageToScreen(vector, rotation);
    if (qFuzzyIsNull(screenVector.x()) && qFuzzyIsNull(screenVector.y()))
    {
        return point;
    }

    const PDFReal step = qDegreesToRadians(stepDegrees);
    const PDFReal radians = std::round(std::atan2(-screenVector.y(), screenVector.x()) / step) * step;
    const QPointF pageDirection = mapScreenToPage(QPointF(std::cos(radians), -std::sin(radians)), rotation);
    const PDFReal distance = qMax(QPointF::dotProduct(vector, pageDirection), 0.0);
    return referencePoint + pageDirection * distance;
}

}   // namespace pdf
