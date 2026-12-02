/*
 * This file is part of Office 2007 Filters for Calligra
 *
 * SPDX-FileCopyrightText: 2010 Sebastian Sauer <sebsauer@kdab.com>
 * SPDX-FileCopyrightText: 2010 Nokia Corporation and /or its subsidiary(-ies).
 *
 * Contact: Suresh Chande suresh.chande@nokia.com
 *
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 */

#include "XlsxXmlDrawingReader.h"
#include "Charting.h"
#include "XlsxChartOdfWriter.h"
#include "XlsxImport.h"
#include "XlsxXmlChartReader.h"
#include "XlsxXmlWorksheetReader.h"
#include "XlsxXmlWorksheetReader_p.h"
#include "DocxMathMLWriter.h"

#include <MsooXmlDiagramReader.h>
#include <MsooXmlRelationships.h>
#include <MsooXmlSchemas.h>
#include <MsooXmlUnits.h>
#include <MsooXmlUtils.h>

#include <KoGenStyles.h>
#include <KoOdfGraphicStyles.h>
#include <KoXmlWriter.h>
#include <QDomDocument>
#include <QFontMetricsF>
#include <QTextStream>

#define MSOOXML_CURRENT_NS "xdr"
#define MSOOXML_CURRENT_CLASS XlsxXmlDrawingReader
#define BIND_READ_CLASS MSOOXML_CURRENT_CLASS

#include <MsooXmlContentTypes.h>
#include <MsooXmlReader_p.h>

// calculates the column width in pixels
int columnWidth2(unsigned long col, unsigned long dx = 0, qreal defaultColumnWidth = 8.43)
{
    QFont font("Arial", 10);
    QFontMetricsF fm(font);
    const qreal characterWidth = fm.boundingRect("h").width();
    defaultColumnWidth *= characterWidth;
    return (defaultColumnWidth * col) + (dx / 1024.0 * defaultColumnWidth);
}

// calculates the row height in pixels
int rowHeight2(unsigned long row, unsigned long dy = 0, qreal defaultRowHeight = 12.75)
{
    return defaultRowHeight * row + dy;
}

// Returns A for 0, B for 1, C for 2, etc.
QString columnName2(uint column)
{
    QString s;
    unsigned digits = 1;
    unsigned offset = 0;
    for (unsigned limit = 26; column >= limit + offset; limit *= 26, ++digits)
        offset += limit;
    for (unsigned col = column - offset; digits; --digits, col /= 26)
        s.prepend(QChar('A' + (col % 26)));
    return s;
}

XlsxDrawingObject::~XlsxDrawingObject()
{
    if (m_type == Chart) {
        delete m_chart;
    }
    delete m_shapeBody;
}

void Cell::appendDrawing(XlsxDrawingObject *obj)
{
    QSharedPointer<XlsxDrawingObject> drawing(obj);
    if (!embedded) {
        embedded = new EmbeddedCellObjects;
    }
    embedded->drawings.append(std::move(drawing));
}

KoXmlWriter *XlsxDrawingObject::setShape(XlsxShape *shape)
{
    m_type = Shape;
    m_shape = shape;

    delete m_shapeBody;
    m_shapeBody = new KoXmlWriter(new QBuffer);
    return m_shapeBody;
}

void XlsxDrawingObject::save(KoXmlWriter *xmlWriter)
{
    switch (m_type) {
    case Unknown: {
        // nothing to do for us
    } break;
    case Chart: {
        m_chart->m_chartWriter->saveIndex(xmlWriter);
    } break;
    case Diagram: {
        xmlWriter->startElement("draw:g");
        xmlWriter->addAttribute("draw:name", "SmartArt Shapes Group");
        xmlWriter->addAttribute("draw:z-index", "0");
        // xmlWriter->addAttribute("table:end-cell-address", fromCellAddress());
        // xmlWriter->addAttribute("table:end-x", rect.width());
        // xmlWriter->addAttribute("table:end-y", rect.height());
        m_diagram->saveIndex(xmlWriter, positionRect());
        xmlWriter->endElement(); // draw:g
    } break;
    case Picture: {
        m_picture->saveXml(xmlWriter);
        delete m_picture;
        m_type = Unknown;
    } break;
    case Shape: {
        Q_ASSERT(m_shapeBody);
        QByteArray data = static_cast<QBuffer *>(m_shapeBody->device())->buffer().constData();
        xmlWriter->addCompleteElement(data);
        delete m_shapeBody;
        m_shapeBody = nullptr;
    } break;
    case Formula: {
        if (m_formulaMathML.isEmpty())
            break;
        xmlWriter->startElement("draw:frame");
        const QString fromAddr = fromCellAddress();
        const QString toAddr = toCellAddress();
        if (!toAddr.isEmpty())
            xmlWriter->addAttribute("table:end-cell-address", toAddr);
        else if (!fromAddr.isEmpty())
            xmlWriter->addAttribute("table:end-cell-address", fromAddr);
        xmlWriter->addAttribute("draw:z-index", "0");
        xmlWriter->startElement("draw:object");
        QDomDocument mathDoc;
        if (mathDoc.setContent(m_formulaMathML, QDomDocument::ParseOption::UseNamespaceProcessing)) {
            QDomElement math = mathDoc.documentElement();
            if (math.localName() == QLatin1String("math") || math.tagName().endsWith(QLatin1String(":math"))) {
                QString mathXml;
                QTextStream out(&mathXml);
                math.save(out, -1, QDomNode::EncodingFromDocument);
                xmlWriter->addCompleteElement(mathXml.toUtf8().constData());
            } else {
                xmlWriter->addCompleteElement(m_formulaMathML.constData());
            }
        } else {
            xmlWriter->addCompleteElement(m_formulaMathML.constData());
        }
        xmlWriter->endElement(); // draw:object
        xmlWriter->endElement(); // draw:frame
    } break;
    }
}

KoXmlWriter *XlsxDrawingObject::pictureWriter()
{
    if (m_type == Unknown) {
        setPicture(new XlsxXmlEmbeddedPicture());
    }
    Q_ASSERT(m_picture);
    return m_picture->pictureWriter();
}

QRect XlsxDrawingObject::positionRect() const
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    if (m_positions.contains(FromAnchor)) {
        qreal defaultColumnWidth = 8.43;
        qreal defaultRowHeight = 12.75;
        const Position f1 = m_positions.value(FromAnchor);
        x = qRound(EMU_TO_POINT(f1.m_colOff));
        y = qRound(EMU_TO_POINT(f1.m_rowOff));
        if (m_positions.contains(ToAnchor)) {
            const Position f2 = m_positions.value(ToAnchor);
            const int columns = f2.m_col - f1.m_col - 1;
            const int rows = f2.m_row - f1.m_row - 1;
            if (columns > 0) {
                width = columnWidth2(columns, EMU_TO_POINT(f2.m_colOff), defaultColumnWidth);
            }
            if (rows > 0) {
                height = rowHeight2(rows, EMU_TO_POINT(f2.m_rowOff), defaultRowHeight);
            }
        } else if (!m_extent.isEmpty()) {
            // One-cell anchors carry their size in xdr:ext instead of a second anchor point.
            width = qRound(EMU_TO_POINT(m_extent.width()));
            height = qRound(EMU_TO_POINT(m_extent.height()));
        }
    }
    return QRect(QPoint(x, y), QSize(qMax(0, width), qMax(0, height)));
}

QString XlsxDrawingObject::cellAddress(const QString &sheetname, int row, int column) const
{
    QString result;
    if (!sheetname.isEmpty())
        result += sheetname + '.';
    result += columnName2(column) + QString::number(row + 1);
    return result;
}

QString XlsxDrawingObject::fromCellAddress() const
{
    if (!m_positions.contains(FromAnchor))
        return QString();
    Position f = m_positions[FromAnchor];
    return cellAddress(m_sheet->m_name, f.m_row, f.m_col);
}

QString XlsxDrawingObject::toCellAddress() const
{
    if (!m_positions.contains(ToAnchor))
        return QString();
    Position f = m_positions[ToAnchor];
    return cellAddress(m_sheet->m_name, f.m_row, f.m_col);
}

bool XlsxDrawingObject::isAnchoredToCell() const
{
    return (m_positions.contains(FromAnchor));
}

XlsxXmlDrawingReaderContext::XlsxXmlDrawingReaderContext(XlsxXmlWorksheetReaderContext *_worksheetReaderContext,
                                                         Sheet *_sheet,
                                                         const QString &_path,
                                                         const QString &_file)
    : MSOOXML::MsooXmlReaderContext(_worksheetReaderContext->relationships)
    , import(_worksheetReaderContext->import)
    , path(_path)
    , file(_file)
    , themes((_worksheetReaderContext->themes))
    , worksheetReaderContext(_worksheetReaderContext)
    , sheet(_sheet)
    , m_groupDepthCounter(0)
{
}

XlsxXmlDrawingReaderContext::~XlsxXmlDrawingReaderContext() = default;

XlsxXmlDrawingReader::XlsxXmlDrawingReader(KoOdfWriters *writers)
    : MSOOXML::MsooXmlCommonReader(writers)
    , m_context(nullptr)
    , m_currentDrawingObject(nullptr)
    , m_anchorType(XlsxDrawingObject::NoAnchor)
    , m_chartNumber(0)
{
    initDrawingML();
}

XlsxXmlDrawingReader::~XlsxXmlDrawingReader()
{
    Q_ASSERT(!m_currentDrawingObject);
}

KoFilter::ConversionStatus XlsxXmlDrawingReader::read(MSOOXML::MsooXmlReaderContext *context)
{
    m_context = dynamic_cast<XlsxXmlDrawingReaderContext *>(context);
    Q_ASSERT(m_context);

    readNext();
    if (!isStartDocument()) {
        return KoFilter::WrongFormat;
    }

    readNext();
    if (!expectEl("xdr:wsDr")) {
        return KoFilter::WrongFormat;
    }

    while (!atEnd()) {
        readNext();
        if (isEndElement() && name() == QLatin1StringView("wsDr")) {
            break;
        }
        if (isStartElement()) {
            TRY_READ_IF(oneCellAnchor)
            ELSE_TRY_READ_IF(twoCellAnchor)
            ELSE_TRY_READ_IF(absoluteAnchor)
            SKIP_UNKNOWN
        }
    }
#if 0
    m_context->saveCurrentCellData();
#endif
    m_context = nullptr;
    return KoFilter::OK;
}

#undef CURRENT_EL
#define CURRENT_EL twoCellAnchor
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_twoCellAnchor()
{
    READ_PROLOGUE

    return read_anchor("twoCellAnchor");

    READ_EPILOGUE
}

#undef CURRENT_EL
#define CURRENT_EL oneCellAnchor
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_oneCellAnchor()
{
    READ_PROLOGUE

    return read_anchor("oneCellAnchor");

    READ_EPILOGUE
}

#undef CURRENT_EL
#define CURRENT_EL absoluteAnchor
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_absoluteAnchor()
{
    READ_PROLOGUE

    return read_anchor("absoluteAnchor");

    READ_EPILOGUE
}

KoFilter::ConversionStatus XlsxXmlDrawingReader::read_anchor(const QString &reference)
{
    class DrawingObjectGuard
    { // like QScopedPointer but sets the pointer to NULL afterwards
    public:
        DrawingObjectGuard(XlsxDrawingObject **obj)
            : m_obj(obj)
        {
        }
        ~DrawingObjectGuard()
        {
            delete *m_obj;
            *m_obj = nullptr;
        }

    private:
        XlsxDrawingObject **m_obj;
    };

    Q_ASSERT(!m_currentDrawingObject);
    m_currentDrawingObject = new XlsxDrawingObject(m_context->sheet);
    DrawingObjectGuard _guard(&m_currentDrawingObject);
    const bool absolute = reference == QLatin1StringView("absoluteAnchor");
    m_svgX = m_svgY = 0;
    m_svgWidth = m_svgHeight = 0;

    while (!atEnd()) {
        readNext();
        if (isEndElement() && name() == reference) {
            break;
        }
        if (isStartElement()) {
            // twoCellAnchor does define the 'from' and 'to' elements which do define the anchor-points
            TRY_READ_IF(from)
            ELSE_TRY_READ_IF(to)
            else if (absolute && isElement("xdr:pos"))
            {
                const auto attrs = attributes();
                m_currentDrawingObject->m_absolutePosition.emplace(attrs.value(QLatin1StringView("x")).toLongLong(),
                                                                   attrs.value(QLatin1StringView("y")).toLongLong());
                skipCurrentElement();
            }
            else if (isElement("xdr:ext"))
            {
                // read_ext expects the qualifed name a:ext
                const QXmlStreamAttributes attrs(attributes());

                READ_ATTR_WITHOUT_NS(cx)
                STRING_TO_INT(cx, m_svgWidth, "ext@cx")
                READ_ATTR_WITHOUT_NS(cy)
                STRING_TO_INT(cy, m_svgHeight, "ext@cy")
                if (m_currentDrawingObject) {
                    m_currentDrawingObject->setExtent(QSize(m_svgWidth, m_svgHeight));
                }
                readNext();
            }
            ELSE_TRY_READ_IF(ext)
            // a shape
            ELSE_TRY_READ_IF(sp)
            // the reference to a picture
            ELSE_TRY_READ_IF(pic)
            // a graphic-frame
            ELSE_TRY_READ_IF(graphicFrame)
            ELSE_TRY_READ_IF(cxnSp)
            ELSE_TRY_READ_IF(grpSp)
            else if (qualifiedName() == QLatin1StringView("mc:AlternateContent")) { TRY_READ(mathAlternateContent) }
            SKIP_UNKNOWN
        }
    }

    if (m_currentDrawingObject->m_type != XlsxDrawingObject::Unknown) {
        if (m_currentDrawingObject->isAnchoredToCell()) {
            XlsxDrawingObject::Position pos = m_currentDrawingObject->m_positions[XlsxDrawingObject::FromAnchor];
            Cell *cell = m_context->sheet->cell(pos.m_col, pos.m_row, true);
            cell->appendDrawing(m_currentDrawingObject);
            m_currentDrawingObject = nullptr;
        } else if (absolute && (m_currentDrawingObject->m_type == XlsxDrawingObject::Chart || m_currentDrawingObject->m_type == XlsxDrawingObject::Formula)) {
            if (m_currentDrawingObject->m_type == XlsxDrawingObject::Chart) {
                auto *chartWriter = m_currentDrawingObject->m_chart->m_chartWriter;
                if (const auto &position = m_currentDrawingObject->m_absolutePosition) {
                    chartWriter->m_x = EMU_TO_POINT(position->first);
                    chartWriter->m_y = EMU_TO_POINT(position->second);
                }
            }
            m_currentDrawingObject->save(body);
        }
    }
    return KoFilter::OK;
}

#undef CURRENT_EL
#define CURRENT_EL from
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_from()
{
    READ_PROLOGUE
#if 0
    m_context->saveCurrentCellData();
#endif
    m_anchorType = XlsxDrawingObject::FromAnchor;
    while (!atEnd()) {
        readNext();
        BREAK_IF_END_OF(CURRENT_EL)
        if (isStartElement()) {
            TRY_READ_IF(col)
            ELSE_TRY_READ_IF(row)
            ELSE_TRY_READ_IF(colOff)
            ELSE_TRY_READ_IF(rowOff)
        }
    }
    m_anchorType = XlsxDrawingObject::NoAnchor;
    READ_EPILOGUE
}

#undef CURRENT_EL
#define CURRENT_EL to
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_to()
{
    READ_PROLOGUE
    m_anchorType = XlsxDrawingObject::ToAnchor;
    while (!atEnd()) {
        readNext();
        BREAK_IF_END_OF(CURRENT_EL)
        if (isStartElement()) {
            TRY_READ_IF(col)
            ELSE_TRY_READ_IF(row)
            ELSE_TRY_READ_IF(colOff)
            ELSE_TRY_READ_IF(rowOff)
        }
    }
    m_anchorType = XlsxDrawingObject::NoAnchor;
    READ_EPILOGUE
}

#undef CURRENT_EL
#define CURRENT_EL col
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_col()
{
    m_currentDrawingObject->m_positions[m_anchorType].m_col = readElementText().toInt(); // default value is zero
    return KoFilter::OK;
}

#undef CURRENT_EL
#define CURRENT_EL row
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_row()
{
    m_currentDrawingObject->m_positions[m_anchorType].m_row = readElementText().toInt(); // default value is zero
    return KoFilter::OK;
}

#undef CURRENT_EL
#define CURRENT_EL colOff
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_colOff()
{
    m_currentDrawingObject->m_positions[m_anchorType].m_colOff = readElementText().toInt(); // default value is zero
    return KoFilter::OK;
}

#undef CURRENT_EL
#define CURRENT_EL rowOff
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_rowOff()
{
    m_currentDrawingObject->m_positions[m_anchorType].m_rowOff = readElementText().toInt(); // default value is zero
    return KoFilter::OK;
}

#undef CURRENT_EL
#define CURRENT_EL graphicFrame
//! graphicFrame (Graphic Frame)
/*! ECMA-376, 20.5.2.16, p. 3524 (SpreadSheetML)
  This element describes a single graphical object frame for a spreadsheet
  which contains a graphical object.

  Parent Elements:
  - [done] absoluteAnchor (§20.5.2.1)
  - [done] grpSp (§20.5.2.17)
  - [done] oneCellAnchor (§20.5.2.24)
  - [done] twoCellAnchor (§20.5.2.33)

  Child Elements:
  - [done] graphic (Graphic Object) (§20.1.2.2.16)
  - nvGraphicFramePr (Non-Visual Properties for a Graphic Frame) (§20.5.2.20)
  - xfrm (2D Transform for Graphic Frame) (§20.5.2.36)
*/
KoFilter::ConversionStatus XlsxXmlDrawingReader::read_graphicFrame()
{
    READ_PROLOGUE

    // TODO: Create a graphic style for the frame.

    MSOOXML::Utils::XmlWriteBuffer buffer;
    body = buffer.setWriter(body);

    while (!atEnd()) {
        readNext();
        BREAK_IF_END_OF(CURRENT_EL)
        if (isStartElement()) {
            TRY_READ_IF_NS(a, graphic)
            SKIP_UNKNOWN
        }
    }

    if (m_currentDrawingObject->m_type == XlsxDrawingObject::Chart) {
        // The chart writer emits its own frame once the anchor has been read.
        body = buffer.releaseWriter();
    } else {
        body = buffer.originalWriter();

        if (m_context->graphicObjectIsGroup) {
            body->startElement("draw:g");
        } else {
            body->startElement("draw:frame");
        }
        buffer.releaseWriter();
        body->endElement(); // draw:g/draw:frame
    }

    READ_EPILOGUE
}

KoFilter::ConversionStatus XlsxXmlDrawingReader::read_mathAlternateContent()
{
    QByteArray mathml;
    bool inA14Choice = false;
    int depth = 0;
    while (!atEnd()) {
        readNext();
        if (isEndElement() && qualifiedName() == QLatin1StringView("mc:AlternateContent") && depth == 0)
            break;
        if (isStartElement()) {
            if (qualifiedName() == QLatin1StringView("mc:Choice")) {
                const QString choiceRequires = attributes().value(QLatin1StringView("Requires")).toString();
                inA14Choice = choiceRequires.contains(QLatin1StringView("a14"));
                ++depth;
                continue;
            }
            if (qualifiedName() == QLatin1StringView("mc:Fallback")) {
                inA14Choice = false;
                ++depth;
                continue;
            }
            if (inA14Choice) {
                const QString local = name().toString();
                const QString ns = namespaceUri().toString();
                const bool isMath = (local == QLatin1StringView("oMath") || local == QLatin1StringView("oMathPara"))
                    && (ns == QLatin1StringView("http://schemas.openxmlformats.org/officeDocument/2006/math")
                        || ns == QLatin1StringView("http://schemas.microsoft.com/office/drawing/2010/main")
                        || ns.endsWith(QLatin1StringView("/math")));
                if (isMath) {
                mathml = DocxMathMLWriter::readMathML(*this, 12.0);
                // DocxMathMLWriter produces a full content.xml-style <math>...</math>; store as-is.
                inA14Choice = false;
                continue;
            }
                // a14:m wrapper - look inside for oMath
                if (local == QLatin1StringView("m")
                    && ns == QLatin1StringView("http://schemas.microsoft.com/office/drawing/2010/main")) {
                    ++depth;
                    continue;
                }
            }
            if (depth > 0) {
                ++depth;
            } else {
                skipCurrentElement();
            }
        } else if (isEndElement()) {
            if (depth > 0)
                --depth;
        }
    }
    if (!mathml.isEmpty() && m_currentDrawingObject) {
        m_currentDrawingObject->m_type = XlsxDrawingObject::Formula;
        m_currentDrawingObject->m_formulaMathML = mathml;
    }
    return KoFilter::OK;
}

XlsxXmlEmbeddedPicture::XlsxXmlEmbeddedPicture()
    : m_pictureWriter(nullptr)
{
    m_pictureBuffer.open(QIODevice::ReadWrite);
}

XlsxXmlEmbeddedPicture::~XlsxXmlEmbeddedPicture()
{
    delete m_pictureWriter;
}

KoXmlWriter *XlsxXmlEmbeddedPicture::pictureWriter()
{
    if (!m_pictureWriter) {
        m_pictureWriter = new KoXmlWriter(&m_pictureBuffer);
    }
    return m_pictureWriter;
}

bool XlsxXmlEmbeddedPicture::saveXml(KoXmlWriter *xmlWriter) // save all needed attributes to .ods
{
    Q_ASSERT(m_pictureWriter);
    if (!m_pictureWriter || !m_pictureWriter->device()->size()) {
        return false;
    }

    xmlWriter->addCompleteElement(m_pictureWriter->device());
    return true;
}

#undef MSOOXML_CURRENT_NS
#define MSOOXML_CURRENT_NS "a" // required for the next header file

// in PPTX we do not have pPr, so p@text:style-name should be added earlier
// #define SETUP_PARA_STYLE_IN_READ_P
#include <MsooXmlCommonReaderImpl.h> // adds a:p, a:pPr, a:t, a:r, etc.

#define DRAWINGML_NS "a"
#define DRAWINGML_PIC_NS "xdr" // DrawingML/Picture
#define DRAWINGML_TXBODY_NS "xdr" // DrawingML/Picture
#define XLSXXMLDRAWINGREADER_CPP

#include <MsooXmlCommonReaderDrawingMLImpl.h> // adds p:pic, etc.
// #include <MsooXmlDrawingReaderTableImpl.h>  // adds a:tbl
