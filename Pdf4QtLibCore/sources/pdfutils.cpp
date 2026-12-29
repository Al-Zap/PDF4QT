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

#include "pdfutils.h"
#include "pdfexception.h"
#include "pdfblpainter.h"

#include <QtGlobal>
#include <QtMath>
#include <QMutex>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QLocale>
#include <QRegularExpression>
#include "pdfdbgheap.h"

#include <jpeglib.h>
#include <ft2build.h>
#include <freetype/freetype.h>
#include <openjpeg.h>
#include <openssl/opensslv.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#define SECURITY_WIN32
#include <Windows.h>
#include <security.h>
#if defined(PDF4QT_USE_PRAGMA_LIB)
#pragma comment(lib, "Secur32.lib")
#pragma comment(lib, "Ncrypt.lib")
#endif
#endif

#ifdef PDF4QT_COMPILER_CLANG
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wregister"
#endif

#ifdef Q_OS_WIN
#pragma warning(push)
#pragma warning(disable:5033)
#endif
#ifndef CMS_NO_REGISTER_KEYWORD
#define CMS_NO_REGISTER_KEYWORD
#endif
#include <lcms2.h>

#ifdef Q_OS_WIN
#pragma warning(pop)
#endif

#ifdef PDF4QT_COMPILER_CLANG
#pragma clang diagnostic pop
#endif

namespace pdf
{

PDFBitReader::PDFBitReader(const QByteArray* stream, Value bitsPerComponent) :
    m_stream(stream),
    m_position(0),
    m_bitsPerComponent(bitsPerComponent),
    m_maximalValue(0),
    m_buffer(0),
    m_bitsInBuffer(0)
{
    if (bitsPerComponent == 0 || bitsPerComponent > 56 ||
        (stream && stream->size() > (std::numeric_limits<int>::max)()))
    {
        throw PDFException(PDFTranslationContext::tr("Invalid bit reader size or component length."));
    }
    m_maximalValue = (Value(1) << bitsPerComponent) - 1;
}

PDFBitReader::Value PDFBitReader::read(PDFBitReader::Value bits)
{
    if (bits > 56 || !m_stream)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid bit count %1.").arg(bits));
    }

    while (m_bitsInBuffer < bits)
    {
        if (m_position < m_stream->size())
        {
            uint8_t currentByte = static_cast<uint8_t>((*m_stream)[m_position++]);
            m_buffer = (m_buffer << 8) | currentByte;
            m_bitsInBuffer += 8;
        }
        else
        {
            throw PDFException(PDFTranslationContext::tr("Not enough data to read %1-bit value.").arg(bits));
        }
    }

    // Now we have enough bits to read the data
    Value value = (m_buffer >> (m_bitsInBuffer - bits)) & ((static_cast<Value>(1) << bits) - static_cast<Value>(1));
    m_bitsInBuffer -= bits;
    return value;
}

PDFBitReader::Value PDFBitReader::look(Value bits) const
{
    if (bits > 56 || !m_stream)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid bit count %1.").arg(bits));
    }
    PDFBitReader temp(*this);

    Value result = 0;
    for (Value i = 0; i < bits; ++i)
    {
        if (!temp.isAtEnd())
        {
            result = (result << 1) | temp.read(1);
        }
        else
        {
            result = (result << 1);
        }
    }

    return result;
}

void PDFBitReader::seek(qint64 position)
{
    if (m_stream && position >= 0 && position <= m_stream->size() && position <= (std::numeric_limits<int>::max)())
    {
        m_position = position;
        m_buffer = 0;
        m_bitsInBuffer = 0;
    }
    else
    {
        throw PDFException(PDFTranslationContext::tr("Can't seek to position %1.").arg(position));
    }
}

void PDFBitReader::skipBytes(Value bytes)
{
    if (!m_stream || bytes > (uint64_t(m_stream->size() - m_position) * 8 + m_bitsInBuffer) / 8)
    {
        throw PDFException(PDFTranslationContext::tr("Can't skip %1 bytes.").arg(bytes));
    }
    // Jakub Melka: if we are lucky, then we just seek to the new position
    if (m_bitsInBuffer == 0)
    {
        if (bytes > uint64_t(m_stream->size() - m_position))
        {
            throw PDFException(PDFTranslationContext::tr("Can't skip %1 bytes.").arg(bytes));
        }
        seek(int64_t(m_position) + int64_t(bytes));
    }
    else
    {
        for (Value i = 0; i < bytes; ++i)
        {
            read(8);
        }
    }
}

void PDFBitReader::alignToBytes()
{
    const Value remainder = m_bitsInBuffer % 8;
    if (remainder > 0)
    {
        read(remainder);

        if (m_bitsInBuffer == 0)
        {
            m_buffer = 0;
        }
    }
}

bool PDFBitReader::isAtEnd() const
{
    return !m_stream || ((m_position >= m_stream->size()) && m_bitsInBuffer == 0);
}

int32_t PDFBitReader::readSignedInt()
{
    const uint32_t value = read(32);
    return *reinterpret_cast<const int32_t*>(&value);
}

int8_t PDFBitReader::readSignedByte()
{
    const uint8_t value = read(8);
    return *reinterpret_cast<const int8_t*>(&value);
}

QByteArray PDFBitReader::readSubstream(int length)
{
    if (!m_stream || length < -1 || (length >= 0 && length > m_stream->size() - m_position))
    {
        throw PDFException(PDFTranslationContext::tr("Invalid substream length %1.").arg(length));
    }

    if (m_bitsInBuffer)
    {
        throw PDFException(PDFTranslationContext::tr("Can't get substream - remaining %1 bits in buffer.").arg(m_bitsInBuffer));
    }

    QByteArray result = m_stream->mid(m_position, length);
    if (length == -1)
    {
        m_position = m_stream->size();
    }
    else
    {
        skipBytes(length);
    }

    return result;
}

PDFBitWriter::PDFBitWriter(Value bitsPerComponent) :
    m_bitsPerComponent(bitsPerComponent),
    m_mask((static_cast<Value>(1) << m_bitsPerComponent) - static_cast<Value>(1)),
    m_buffer(0),
    m_bitsInBuffer(0)
{

}

void PDFBitWriter::write(Value value)
{
    m_buffer = (m_buffer << m_bitsPerComponent) | (value & m_mask);
    m_bitsInBuffer += m_bitsPerComponent;

    flush(false);
}

void PDFBitWriter::flush(bool alignToByteBoundary)
{
    if (m_bitsInBuffer >= 8)
    {
        Value remainder = m_bitsInBuffer % 8;
        Value alignedBuffer = m_buffer >> remainder;
        Value bitsToWrite = m_bitsInBuffer - remainder;
        Value bytesToWrite = bitsToWrite / 8;

        for (Value byteIndex = 0; byteIndex < bytesToWrite; ++byteIndex)
        {
            const Value shift = (bytesToWrite - 1 - byteIndex) * 8;
            m_outputByteArray.push_back(static_cast<char>(static_cast<uint8_t>((alignedBuffer >> shift) & 0xFF)));
        }

        m_bitsInBuffer = remainder;
    }

    if (alignToByteBoundary && m_bitsInBuffer > 0)
    {
        Value missingBits = 8 - m_bitsInBuffer % 8;
        m_buffer = m_buffer << missingBits;
        m_bitsInBuffer += missingBits;
        flush(false);
    }
}

std::vector<PDFDependentLibraryInfo> PDFDependentLibraryInfo::getLibraryInfo()
{
    std::vector<PDFDependentLibraryInfo> result;

#define INFO_EXPAND_AND_STRINGIFY(x) INFO_TO_STRING(x)
#define INFO_TO_STRING(x) #x

    // Jakub Melka: iterate all used libraries, fill info...

    // Qt
    PDFDependentLibraryInfo qtInfo;
    qtInfo.library = tr("Qt");
    qtInfo.license = tr("LGPLv3");
    qtInfo.version = QT_VERSION_STR;
    qtInfo.url = tr("https://www.qt.io/");
    result.emplace_back(qMove(qtInfo));

    // libjpeg-turbo
    PDFDependentLibraryInfo libjpegInfo;
    libjpegInfo.library = tr("libjpeg-turbo");
    libjpegInfo.license = tr("permissive + ack.");
    libjpegInfo.url = tr("https://libjpeg-turbo.org/");
    libjpegInfo.version = INFO_EXPAND_AND_STRINGIFY(LIBJPEG_TURBO_VERSION);
    result.emplace_back(qMove(libjpegInfo));

    // FreeType
    FT_Library ftLibrary;
    FT_Init_FreeType(&ftLibrary);
    FT_Int ftMajor = 0;
    FT_Int ftMinor = 0;
    FT_Int ftPatch = 0;
    FT_Library_Version(ftLibrary, &ftMajor, &ftMinor, &ftPatch);
    FT_Done_FreeType(ftLibrary);
    PDFDependentLibraryInfo freetypeInfo;
    freetypeInfo.library = tr("FreeType");
    freetypeInfo.license = tr("FTL");
    freetypeInfo.version = tr("%1.%2.%3").arg(ftMajor).arg(ftMinor).arg(ftPatch);
    freetypeInfo.url = tr("https://www.freetype.org/index.html");
    result.emplace_back(qMove(freetypeInfo));

    // OpenJPEG
    PDFDependentLibraryInfo openjpegInfo;
    openjpegInfo.library = tr("OpenJPEG");
    openjpegInfo.license = tr("2-clause MIT license");
    openjpegInfo.version = opj_version();
    openjpegInfo.url = tr("https://www.openjpeg.org/");
    result.emplace_back(qMove(openjpegInfo));

    // OpenSSL
    PDFDependentLibraryInfo opensslInfo;
    opensslInfo.library = tr("OpenSSL");
    opensslInfo.license = tr("Apache 2.0");
    opensslInfo.version = OPENSSL_VERSION_TEXT;
    opensslInfo.url = tr("https://www.openssl.org/");
    result.emplace_back(qMove(opensslInfo));

    // LittleCMS 2.x
    const int lcmsMajor = LCMS_VERSION / 1000;
    const int lcmsMinor = (LCMS_VERSION % 1000) / 10;
    PDFDependentLibraryInfo lcms2Info;
    lcms2Info.library = tr("LittleCMS");
    lcms2Info.license = tr("2-clause MIT license");
    lcms2Info.version = tr("%1.%2").arg(lcmsMajor).arg(lcmsMinor);;
    lcms2Info.url = tr("http://www.littlecms.com/");
    result.emplace_back(qMove(lcms2Info));

    // zlib
    PDFDependentLibraryInfo zlibInfo;
    zlibInfo.library = tr("zlib");
    zlibInfo.license = tr("zlib specific");
    zlibInfo.version = ZLIB_VERSION;
    zlibInfo.url = tr("https://zlib.net/");
    result.emplace_back(qMove(zlibInfo));

    // blend2d
    const uint32_t blend2dVersion = PDFBLPaintDevice::getVersion();
    const int blend2dMajor = (blend2dVersion >> 16) & 0xFF;
    const int blend2dMinor = (blend2dVersion >> 8) & 0xFF;
    const int blend2dPatch = (blend2dVersion) & 0xFF;
    PDFDependentLibraryInfo blend2dInfo;
    blend2dInfo.library = tr("Blend2D");
    blend2dInfo.license = tr("zlib specific");
    blend2dInfo.version = QString("%1.%2.%3").arg(blend2dMajor).arg(blend2dMinor).arg(blend2dPatch);
    blend2dInfo.url = tr("https://blend2d.com/");
    result.emplace_back(qMove(blend2dInfo));

    return result;
}

void PDFClosedIntervalSet::addInterval(PDFInteger low, PDFInteger high)
{
    m_intervals.emplace_back(low, high);
    normalize();
}

void PDFClosedIntervalSet::merge(const PDFClosedIntervalSet& other)
{
    m_intervals.insert(m_intervals.end(), other.m_intervals.cbegin(), other.m_intervals.cend());
    normalize();
}

bool PDFClosedIntervalSet::isCovered(PDFInteger low, PDFInteger high)
{
    PDFClosedIntervalSet temporary;
    temporary.addInterval(low, high);
    return *this == temporary;
}

PDFInteger PDFClosedIntervalSet::getTotalLength() const
{
    return std::accumulate(m_intervals.cbegin(), m_intervals.cend(), PDFInteger(0), [](PDFInteger count, const auto& b) { return count + b.second - b.first + 1; });
}

QString PDFClosedIntervalSet::toText(bool withoutBrackets) const
{
    QStringList intervals;

    if (withoutBrackets)
    {
        for (const ClosedInterval& interval : m_intervals)
        {
            if (interval.first == interval.second)
            {
                intervals << QString::number(interval.first);
            }
            else
            {
                intervals << QString("%1-%2").arg(interval.first).arg(interval.second);
            }
        }
    }
    else
    {
        for (const ClosedInterval& interval : m_intervals)
        {
            intervals << QString("[%1 - %2]").arg(interval.first).arg(interval.second);
        }
    }

    return intervals.join(", ");
}

std::vector<PDFInteger> PDFClosedIntervalSet::unfold() const
{
    std::vector<PDFInteger> result(getTotalLength(), 0);

    auto it = result.begin();
    for (auto [first, last] : m_intervals)
    {
        PDFInteger rangeSize = last - first + 1;
        std::iota(it, std::next(it, rangeSize), first);
        std::advance(it, rangeSize);
    }
    Q_ASSERT(it == result.end());

    return result;
}

void PDFClosedIntervalSet::translate(PDFInteger offset)
{
    for (auto& interval : m_intervals)
    {
        interval.first += offset;
        interval.second += offset;
    }
}

PDFClosedIntervalSet PDFClosedIntervalSet::parse(PDFInteger first, PDFInteger last, const QString& text, QString* errorMessage)
{
    PDFClosedIntervalSet result;
    *errorMessage = QString();

    QStringList parts = text.split(",", Qt::SkipEmptyParts, Qt::CaseSensitive);
    for (QString part : parts)
    {
        part = part.trimmed();

        int separatorPos = part.indexOf(QChar('-'));
        const bool isRange = separatorPos != -1;

        if (isRange)
        {
            const bool isLowerBoundDefined = part.front() != QChar('-');
            const bool isUpperBoundDefined = part.back() != QChar('-');

            QString lowerString = part.left(separatorPos);
            QString upperString = part.mid(separatorPos + 1);

            bool ok1 = true;
            bool ok2 = true;

            PDFInteger lower = isLowerBoundDefined ? lowerString.toLongLong(&ok1) : first;
            PDFInteger upper = isUpperBoundDefined ? upperString.toLongLong(&ok2) : last;

            if (!ok1)
            {
                *errorMessage = PDFTranslationContext::tr("Can't convert '%1' to a number.").arg(lowerString);
                break;
            }

            if (!ok2)
            {
                *errorMessage = PDFTranslationContext::tr("Can't convert '%1' to a number.").arg(upperString);
                break;
            }

            if (lower > upper)
            {
                *errorMessage = PDFTranslationContext::tr("Closed interval [%1, %2] is invalid.").arg(lower).arg(upper);
                break;
            }

            // A page out of the document would be read by the caller, and a huge
            // range would exhaust the memory, when it is unfolded.
            if (lower < first || upper > last)
            {
                *errorMessage = PDFTranslationContext::tr("Page %1 doesn't exist, the document has %2 pages.").arg(lower < first || lower > last ? lower : last + 1).arg(last);
                break;
            }

            result.addInterval(lower, upper);
        }
        else
        {
            bool ok = true;
            PDFInteger value = part.toLongLong(&ok);

            if (!ok)
            {
                *errorMessage = PDFTranslationContext::tr("Can't convert '%1' to a number.").arg(part);
                break;
            }

            if (value < first || value > last)
            {
                *errorMessage = PDFTranslationContext::tr("Page %1 doesn't exist, the document has %2 pages.").arg(value).arg(last);
                break;
            }

            result.addValue(value);
        }
    }

    if (!errorMessage->isEmpty())
    {
        // Clear the result, error occured
        result = PDFClosedIntervalSet();
    }

    result.normalize();
    return result;
}

void PDFClosedIntervalSet::normalize()
{
    // Algorithm:
    //   1) sort all ranges
    //   2) merge adjacent ones

    std::sort(m_intervals.begin(), m_intervals.end());

    std::vector<ClosedInterval> intervals;
    auto it = m_intervals.cbegin();
    auto itEnd = m_intervals.cend();

    while (it != itEnd)
    {
        ClosedInterval interval = *it++;

        while (it != itEnd && overlapsOrAdjacent(interval, *it))
        {
            interval = std::make_pair(qMin(interval.first, it->first), qMax(interval.second, it->second));
            ++it;
        }

        intervals.push_back(interval);
    }

    m_intervals = qMove(intervals);
}

bool PDFClosedIntervalSet::overlapsOrAdjacent(ClosedInterval a, ClosedInterval b)
{
    if (a.first > b.first)
    {
        std::swap(a, b);
    }

    // There are 3 cases
    //   a      b
    // |---|  |---|      1)
    //
    //   a    b
    // |---||---|        2)
    //
    //   a   b
    // |---|             3)
    //    |---|
    //
    // We cover cases 2) and 3) with following condition:
    // [a1, a2], [b1, b2]
    // b1 <= a2 + 1, because we can have intervals [1,2], [3,4] - these should be merged

    return b.first <= a.second + 1;
}

bool PDFStringUtils::parseNumber(const QString& text, PDFReal& number)
{
    const QString trimmed = text.trimmed();
    bool ok = false;
    PDFReal value = trimmed.toDouble(&ok);

    if (!ok && trimmed.contains(QChar(',')))
    {
        static const QRegularExpression thousandsExpression(QStringLiteral("^[+-]?[1-9]\\d{0,2}(?:,\\d{3})+(?:\\.\\d*)?$"));
        const bool isSingleComma = trimmed.count(QChar(',')) == 1 && !trimmed.contains(QChar('.'));
        const bool isDecimalCommaLocale = QLocale().decimalPoint() == QLatin1String(",");

        if (thousandsExpression.match(trimmed).hasMatch() && !(isSingleComma && isDecimalCommaLocale))
        {
            value = QString(trimmed).remove(QChar(',')).toDouble(&ok);
        }
        else if (isSingleComma)
        {
            value = QString(trimmed).replace(QChar(','), QChar('.')).toDouble(&ok);
        }
    }

    if (!ok)
    {
        value = QLocale().toDouble(trimmed, &ok);
    }

    if (ok)
    {
        number = value;
    }
    return ok;
}

bool PDFStringUtils::isNaturallyLess(const QString& left, const QString& right)
{
    qsizetype i = 0;
    qsizetype j = 0;
    while (i < left.size() && j < right.size())
    {
        if (left[i].isDigit() && right[j].isDigit())
        {
            qsizetype iEnd = i;
            qsizetype jEnd = j;
            while (iEnd < left.size() && left[iEnd].isDigit())
            {
                ++iEnd;
            }
            while (jEnd < right.size() && right[jEnd].isDigit())
            {
                ++jEnd;
            }

            // Numbers are compared without the leading zeros: first by the length, then by the digits
            QStringView leftNumber = QStringView(left).mid(i, iEnd - i);
            QStringView rightNumber = QStringView(right).mid(j, jEnd - j);
            while (leftNumber.size() > 1 && leftNumber.front() == QChar('0'))
            {
                leftNumber = leftNumber.mid(1);
            }
            while (rightNumber.size() > 1 && rightNumber.front() == QChar('0'))
            {
                rightNumber = rightNumber.mid(1);
            }
            if (leftNumber.size() != rightNumber.size())
            {
                return leftNumber.size() < rightNumber.size();
            }
            const int compare = leftNumber.compare(rightNumber);
            if (compare != 0)
            {
                return compare < 0;
            }

            i = iEnd;
            j = jEnd;
            continue;
        }

        const QChar leftChar = left[i].toCaseFolded();
        const QChar rightChar = right[j].toCaseFolded();
        if (leftChar != rightChar)
        {
            return leftChar < rightChar;
        }
        ++i;
        ++j;
    }

    if ((left.size() - i) != (right.size() - j))
    {
        return (left.size() - i) < (right.size() - j);
    }

    return left < right;
}

QString PDFSysUtils::getUserName()
{
#ifdef Q_OS_WIN
    const EXTENDED_NAME_FORMAT nameFormat = NameDisplay;
    std::vector<WCHAR> buffer;
    ULONG size = 0;
    GetUserNameExW(nameFormat, NULL, &size);
    if (GetLastError() == ERROR_MORE_DATA)
    {
        ++size;
        buffer.resize(size);
        if (GetUserNameExW(nameFormat, buffer.data(), &size))
        {
            return QString::fromWCharArray(buffer.data());
        }
    }
#endif

    QString userName = qgetenv("USER");
    if (userName.isEmpty())
    {
        userName = qgetenv("USERNAME");
    }
    return userName;
}

bool PDFSysUtils::releaseFreeMemory()
{
#if defined(__GLIBC__)
    static std::atomic<qint64> s_lastRelease(std::numeric_limits<qint64>::min() / 2);
    static const QElapsedTimer s_timer = []() { QElapsedTimer timer; timer.start(); return timer; }();

    const qint64 now = s_timer.elapsed();
    qint64 lastRelease = s_lastRelease.load(std::memory_order_relaxed);
    if (now - lastRelease < MINIMAL_RELEASE_INTERVAL_MS ||
        !s_lastRelease.compare_exchange_strong(lastRelease, now, std::memory_order_relaxed))
    {
        // Memory has been released recently, or another thread releases it just now
        return false;
    }

    malloc_trim(0);
#endif
    return true;
}

QString PDFSysUtils::getSharedApplicationDataDirectory()
{
    const QStringList locations = QStandardPaths::standardLocations(QStandardPaths::AppDataLocation);
    if (locations.isEmpty())
    {
        return QDir::homePath() + QStringLiteral("/.pdf4qt");
    }

    QString location = QDir::fromNativeSeparators(locations.front());

    static const QString SharedApplicationName = QStringLiteral("PDF4QT Editor");
    const QString applicationName = QCoreApplication::applicationName();
    if (QCoreApplication::organizationName() == QLatin1String("MelkaJ") &&
        !applicationName.isEmpty() &&
        applicationName != SharedApplicationName &&
        location.endsWith(QChar('/') + applicationName))
    {
        location.chop(applicationName.size());
        location += SharedApplicationName;
    }

    return location;
}

bool PDFSysUtils::isNetworkPath(const QString& fileName)
{
    auto isSeparator = [](QChar character) { return character == QChar('/') || character == QChar('\\'); };
    const QString path = fileName.trimmed();
    return path.size() > 2 && isSeparator(path[0]) && isSeparator(path[1]);
}

QString PDFSysUtils::getNetworkPathServer(const QString& fileName)
{
    if (!isNetworkPath(fileName))
    {
        return QString();
    }

    QString path = fileName.trimmed().mid(2);
    path.replace(QChar('\\'), QChar('/'));
    return path.section(QChar('/'), 0, 0).toLower();
}

QChar PDFSysUtils::getListSeparator(const QLocale& locale)
{
    return locale.decimalPoint() == QStringLiteral(",") ? QChar(';') : QChar(',');
}

QChar PDFSysUtils::getSystemListSeparator()
{
#ifdef Q_OS_WIN
    WCHAR buffer[8] = { };
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SLIST, buffer, static_cast<int>(std::size(buffer))) == 2)
    {
        // Only a single character, which can't be a part of a value, is used
        const QChar separator = QChar(static_cast<char16_t>(buffer[0]));
        if (!separator.isLetterOrNumber() && !separator.isSpace() && separator != QChar('"') && separator != QChar('\''))
        {
            return separator;
        }
    }
#endif

    return getListSeparator(QLocale::system());
}

struct PDFAuthorSettingsHolder
{
    QMutex mutex;
    PDFAuthorSettings::AuthorNameMode mode = PDFAuthorSettings::AuthorNameMode::Anonymous;
    QString customAuthorName;
};

static PDFAuthorSettingsHolder s_authorSettings;

QString PDFAuthorSettings::getAnonymousAuthorName()
{
    // Intentionally not translated - author name is stored in the document,
    // so it should not depend on the current language of the application.
    return QString("Unknown");
}

QString PDFAuthorSettings::getAuthorName()
{
    QMutexLocker locker(&s_authorSettings.mutex);

    switch (s_authorSettings.mode)
    {
        case AuthorNameMode::SystemUserName:
        {
            QString userName = PDFSysUtils::getUserName();
            if (!userName.isEmpty())
            {
                return userName;
            }
            break;
        }

        case AuthorNameMode::CustomName:
        {
            QString customAuthorName = s_authorSettings.customAuthorName.trimmed();
            if (!customAuthorName.isEmpty())
            {
                return customAuthorName;
            }
            break;
        }

        default:
            break;
    }

    return getAnonymousAuthorName();
}

PDFAuthorSettings::AuthorNameMode PDFAuthorSettings::getAuthorNameMode()
{
    QMutexLocker locker(&s_authorSettings.mutex);
    return s_authorSettings.mode;
}

QString PDFAuthorSettings::getCustomAuthorName()
{
    QMutexLocker locker(&s_authorSettings.mutex);
    return s_authorSettings.customAuthorName;
}

void PDFAuthorSettings::setAuthorName(AuthorNameMode mode, const QString& customAuthorName)
{
    QMutexLocker locker(&s_authorSettings.mutex);
    s_authorSettings.mode = mode;
    s_authorSettings.customAuthorName = customAuthorName;
}

PDFColorScale::PDFColorScale() :
    m_min(0.0),
    m_max(0.0)
{

}

PDFColorScale::PDFColorScale(PDFReal min, PDFReal max) :
    m_min(min),
    m_max(max)
{
    m_colorScales = {
        Qt::blue,
        Qt::cyan,
        Qt::green,
        Qt::yellow,
        Qt::red
    };
}

QColor PDFColorScale::map(PDFReal value) const
{
    PDFReal correctedValue = qBound(m_min, value, m_max);
    PDFReal intervalValue = interpolate(correctedValue, m_min, m_max, 0.0, PDFReal(m_colorScales.size() - 1));
    PDFReal indexValue = qFloor(intervalValue);
    int index = indexValue;
    PDFReal fractionValue = intervalValue - index;

    if (index == int(m_colorScales.size()) - 1)
    {
        --index;
        fractionValue = 1.0;
    }

    Q_ASSERT(index + 1 < static_cast<int>(m_colorScales.size()));

    const QColor& leftValue = m_colorScales[index];
    const QColor& rightValue = m_colorScales[index + 1];

    qreal r = (1.0 - fractionValue) * leftValue.redF() + fractionValue * rightValue.redF();
    qreal g = (1.0 - fractionValue) * leftValue.greenF() + fractionValue * rightValue.greenF();
    qreal b = (1.0 - fractionValue) * leftValue.blueF() + fractionValue * rightValue.blueF();

    return QColor::fromRgbF(r, g, b);
}

QDataStream& operator<<(QDataStream& stream, long unsigned int i)
{
    stream << quint64(i);
    return stream;
}

QDataStream& operator>>(QDataStream& stream, long unsigned int &i)
{
    quint64 value = 0;
    stream >> value;
    i = value;
    return stream;
}

double PDFGeometryUtils::getIntersectionOverUnion(const QRectF& first, const QRectF& second)
{
    const QRectF intersection = first.intersected(second);
    if (intersection.isEmpty())
    {
        return 0.0;
    }

    const double intersectionArea = intersection.width() * intersection.height();
    const double unionArea = first.width() * first.height() + second.width() * second.height() - intersectionArea;
    return unionArea > 0.0 ? intersectionArea / unionArea : 0.0;
}

QRect PDFGeometryUtils::getPixelRect(const QRectF& rect, QSize size)
{
    const int left = qBound(0, int(std::floor(rect.left())), size.width());
    const int top = qBound(0, int(std::floor(rect.top())), size.height());
    const int right = qBound(0, int(std::ceil(rect.right())), size.width());
    const int bottom = qBound(0, int(std::ceil(rect.bottom())), size.height());
    return QRect(QPoint(left, top), QPoint(right - 1, bottom - 1));
}

double PDFGeometryUtils::getPathArea(const QPainterPath& path)
{
    // Jakub Melka: the area is the half of the integral of x dy - y dx over the boundary.
    // Line segment from p to q contributes p x q, cubic curve with the control points
    // P0..P3 contributes (6 P0xP1 + 3 P0xP2 + P0xP3 + 3 P1xP2 + 3 P1xP3 + 6 P2xP3) / 10.
    auto cross = [](const QPointF& p, const QPointF& q) { return p.x() * q.y() - p.y() * q.x(); };

    double doubleArea = 0.0;
    QPointF subpathStart;
    QPointF current;

    const int count = path.elementCount();
    for (int i = 0; i < count; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        const QPointF point(element.x, element.y);

        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                // Previous subpath is closed implicitly
                doubleArea += cross(current, subpathStart);
                subpathStart = point;
                current = point;
                break;

            case QPainterPath::LineToElement:
                doubleArea += cross(current, point);
                current = point;
                break;

            case QPainterPath::CurveToElement:
            {
                if (i + 2 >= count)
                {
                    // Incomplete curve (cannot be created by the QPainterPath interface)
                    i = count;
                    break;
                }

                const QPointF p0 = current;
                const QPointF p1 = point;
                const QPointF p2(path.elementAt(i + 1).x, path.elementAt(i + 1).y);
                const QPointF p3(path.elementAt(i + 2).x, path.elementAt(i + 2).y);
                doubleArea += (6.0 * cross(p0, p1) + 3.0 * cross(p0, p2) + cross(p0, p3) +
                               3.0 * cross(p1, p2) + 3.0 * cross(p1, p3) + 6.0 * cross(p2, p3)) / 10.0;
                current = p3;
                i += 2;
                break;
            }

            case QPainterPath::CurveToDataElement:
                break;
        }
    }

    doubleArea += cross(current, subpathStart);
    return doubleArea * 0.5;
}

double PDFGeometryUtils::getPathLength(const QPainterPath& path)
{
    // Jakub Melka: the length of a curve is the integral of its speed, which is computed
    // by the Gauss-Legendre quadrature of five points on each of sixteen parts of the curve.
    // The speed is smooth, the relative error for the arcs is far below 1e-9.
    constexpr int CURVE_PARTS = 16;
    constexpr std::array<double, 5> GAUSS_NODES = { -0.9061798459386640, -0.5384693101056831, 0.0, 0.5384693101056831, 0.9061798459386640 };
    constexpr std::array<double, 5> GAUSS_WEIGHTS = { 0.2369268850561891, 0.4786286704993665, 0.5688888888888889, 0.4786286704993665, 0.2369268850561891 };

    double length = 0.0;
    QPointF current;

    const int count = path.elementCount();
    for (int i = 0; i < count; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        const QPointF point(element.x, element.y);

        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                current = point;
                break;

            case QPainterPath::LineToElement:
                length += std::hypot(point.x() - current.x(), point.y() - current.y());
                current = point;
                break;

            case QPainterPath::CurveToElement:
            {
                if (i + 2 >= count)
                {
                    i = count;
                    break;
                }

                const QPointF p0 = current;
                const QPointF p1 = point;
                const QPointF p2(path.elementAt(i + 1).x, path.elementAt(i + 1).y);
                const QPointF p3(path.elementAt(i + 2).x, path.elementAt(i + 2).y);

                const QPointF d0 = (p1 - p0) * 3.0;
                const QPointF d1 = (p2 - p1) * 3.0;
                const QPointF d2 = (p3 - p2) * 3.0;
                for (int part = 0; part < CURVE_PARTS; ++part)
                {
                    for (size_t node = 0; node < GAUSS_NODES.size(); ++node)
                    {
                        const double t = (part + 0.5 + 0.5 * GAUSS_NODES[node]) / CURVE_PARTS;
                        const double s = 1.0 - t;
                        const QPointF derivative = d0 * (s * s) + d1 * (2.0 * s * t) + d2 * (t * t);
                        length += GAUSS_WEIGHTS[node] * 0.5 / CURVE_PARTS * std::hypot(derivative.x(), derivative.y());
                    }
                }

                current = p3;
                i += 2;
                break;
            }

            case QPainterPath::CurveToDataElement:
                break;
        }
    }

    return length;
}

bool PDFGeometryUtils::getCircleThroughPoints(const QPointF& p1, const QPointF& p2, const QPointF& p3, QPointF& center, double& radius)
{
    // Jakub Melka: the center is computed relative to the first point for better precision
    const QPointF b = p2 - p1;
    const QPointF c = p3 - p1;
    const double d = 2.0 * (b.x() * c.y() - b.y() * c.x());
    const double scale = (std::max)({ std::abs(b.x()), std::abs(b.y()), std::abs(c.x()), std::abs(c.y()) });

    // Points on a line (relative to the size of the triangle)
    if (scale <= 0.0 || std::abs(d) <= 1e-9 * scale * scale)
    {
        return false;
    }

    const double bb = b.x() * b.x() + b.y() * b.y();
    const double cc = c.x() * c.x() + c.y() * c.y();
    const QPointF relativeCenter((c.y() * bb - b.y() * cc) / d, (b.x() * cc - c.x() * bb) / d);
    center = p1 + relativeCenter;
    radius = std::hypot(relativeCenter.x(), relativeCenter.y());
    return true;
}

double PDFGeometryUtils::getArcSweep(const QPointF& center, const QPointF& start, const QPointF& end, const QPointF& throughPoint)
{
    constexpr double fullAngle = 2.0 * M_PI;

    // Angle from the start in the positive direction, in the range [0, 2 pi)
    auto getAngleFromStart = [&](const QPointF& point)
    {
        const double startAngle = std::atan2(start.y() - center.y(), start.x() - center.x());
        double angle = std::atan2(point.y() - center.y(), point.x() - center.x()) - startAngle;
        while (angle < 0.0)
        {
            angle += fullAngle;
        }
        while (angle >= fullAngle)
        {
            angle -= fullAngle;
        }
        return angle;
    };

    const double endAngle = getAngleFromStart(end);
    const double throughAngle = getAngleFromStart(throughPoint);

    // The arc goes in the positive direction, if the point lies between the start
    // and the end in this direction, otherwise it goes the other way
    return (throughAngle < endAngle) ? endAngle : endAngle - fullAngle;
}

QPainterPath PDFGeometryUtils::createArcPath(const QPointF& center, double radius, double startAngle, double sweepAngle)
{
    constexpr double maximalSegmentAngle = M_PI / 8.0;

    auto pointAt = [&](double angle) { return center + QPointF(std::cos(angle), std::sin(angle)) * radius; };
    auto tangentAt = [](double angle) { return QPointF(-std::sin(angle), std::cos(angle)); };

    QPainterPath path;
    path.moveTo(pointAt(startAngle));

    const int segmentCount = (std::max)(1, int(std::ceil(std::abs(sweepAngle) / maximalSegmentAngle - 1e-9)));
    const double segmentAngle = sweepAngle / segmentCount;

    // Distance of the control points from the ends of the curve, which is the best
    // cubic approximation of the arc (the curve touches the arc in its middle)
    const double controlDistance = 4.0 / 3.0 * std::tan(segmentAngle / 4.0) * radius;

    for (int i = 0; i < segmentCount; ++i)
    {
        const double angle1 = startAngle + segmentAngle * i;
        const double angle2 = (i + 1 == segmentCount) ? startAngle + sweepAngle : angle1 + segmentAngle;
        path.cubicTo(pointAt(angle1) + tangentAt(angle1) * controlDistance,
                     pointAt(angle2) - tangentAt(angle2) * controlDistance,
                     pointAt(angle2));
    }

    return path;
}

}   // namespace pdf
