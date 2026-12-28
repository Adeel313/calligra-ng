/* This file is part of the KDE project

   SPDX-FileCopyrightText: 2014 Lassi Nieminen <lassniem@gmail.com>

   SPDX-License-Identifier: LGPL-2.0-or-later
*/

// Own
#include "DocxStyleWriter.h"

// Qt
#include <QBuffer>
#include <QByteArray>
#include <algorithm>
#include <utility>

// Calligra
#include <KoOdfStyle.h>
#include <KoOdfStyleManager.h>
#include <KoOdfStyleProperties.h>
#include <KoXmlWriter.h>
#include <OdfReaderContext.h>

// This filter
#include "DocxStyleHelper.h"
#include "OdfReaderDocxContext.h"

// ----------------------------------------------------------------
//                     class DocxStyleWriter

DocxStyleWriter::DocxStyleWriter(OdfReaderContext *context)
    : m_readerContext(context)
    , m_documentContent()
    , m_documentIO(&m_documentContent)
{
    m_documentWriter = new KoXmlWriter(&m_documentIO);
}

DocxStyleWriter::~DocxStyleWriter()
{
    delete m_documentWriter;
}

QByteArray DocxStyleWriter::documentContent() const
{
    return m_documentContent;
}

void DocxStyleWriter::read(const QMap<int, QString> &tocStyles)
{
    KoOdfStyleManager *manager = m_readerContext->styleManager();
    m_documentWriter->startElement("w:styles");
    m_documentWriter->addAttribute("xmlns:r", "http://schemas.openxmlformats.org/officeDocument/2006/relationships");
    m_documentWriter->addAttribute("xmlns:w", "http://schemas.openxmlformats.org/wordprocessingml/2006/main");

    KoOdfStyle *paragraphDefault = nullptr;
    KoOdfStyleProperties runDefaults;
    for (KoOdfStyle *style : manager->defaultStyles()) {
        if (style->isFromStylesXml() && style->family() == QLatin1String("paragraph")) {
            paragraphDefault = style;
            if (auto *properties = style->properties("style:text-properties"))
                runDefaults.copyPropertiesFrom(*properties);
        }
    }
    for (KoOdfStyle *style : manager->defaultStyles()) {
        if (style->isFromStylesXml() && style->family() == QLatin1String("text")) {
            if (auto *properties = style->properties("style:text-properties"))
                runDefaults.copyPropertiesFrom(*properties);
        }
    }
    // Document-wide run defaults belong in rPrDefault, before pPrDefault.
    // Putting rPr under pPrDefault does not set the default font for runs.
    m_documentWriter->startElement("w:docDefaults");
    m_documentWriter->startElement("w:rPrDefault");
    m_documentWriter->startElement("w:rPr");
    DocxStyleHelper::handleTextStyles(&runDefaults, m_documentWriter);
    m_documentWriter->endElement(); // w:rPr
    m_documentWriter->endElement(); // w:rPrDefault
    if (paragraphDefault) {
        m_documentWriter->startElement("w:pPrDefault");
        m_documentWriter->startElement("w:pPr");
        DocxStyleHelper::handleParagraphStyles(paragraphDefault->properties("style:paragraph-properties"), m_documentWriter);
        m_documentWriter->endElement(); // w:pPr
        m_documentWriter->endElement(); // w:pPrDefault
    }
    m_documentWriter->endElement(); // w:docDefaults

    QList<KoOdfStyle *> styles = manager->styles();
    foreach (KoOdfStyle *style, styles) {
        if (!style->isFromStylesXml()) {
            continue;
        }
        QString family = style->family();
        QString parent = style->parent();

        bool replacedTocStyle = false;
        for (auto it = tocStyles.cbegin(); it != tocStyles.cend(); ++it) {
            if (style->name() == QStringLiteral("TOC%1").arg(it.key()) && style->name() != it.value()) replacedTocStyle = true;
        }
        if (family == QLatin1String("paragraph") && replacedTocStyle) continue;

        if (family == "paragraph") {
            m_documentWriter->startElement("w:style");
            m_documentWriter->addAttribute("w:type", "paragraph");
            const auto styleId = DocxStyleHelper::paragraphStyleId(style);
            m_documentWriter->addAttribute("w:styleId", styleId);
            if (styleId == QLatin1String("Normal")) {
                m_documentWriter->addAttribute("w:default", 1);
            }
            m_documentWriter->startElement("w:name");
            QString displayName = style->displayName();
            if (displayName.isEmpty()) {
                displayName = style->name();
            }
            m_documentWriter->addAttribute("w:val", displayName);
            m_documentWriter->endElement(); // w:name
            if (!parent.isEmpty()) {
                m_documentWriter->startElement("w:basedOn");
                auto *base = manager->style(parent, "paragraph");
                m_documentWriter->addAttribute("w:val", base ? DocxStyleHelper::paragraphStyleId(base) : parent);
                m_documentWriter->endElement(); // w:basedOn
            }
            m_documentWriter->startElement("w:pPr");
            KoOdfStyleProperties *paragraphProperties = style->properties("style:paragraph-properties");
            DocxStyleHelper::ParagraphExtras extras;
            if (auto *context = dynamic_cast<OdfReaderDocxContext *>(m_readerContext)) {
                extras.tabStops = context->tabStopsForStyle(style->name());
            }
            DocxStyleHelper::handleParagraphStyles(paragraphProperties, m_documentWriter, extras);
            m_documentWriter->endElement(); // w:pPr
            KoOdfStyleProperties *textProperties = style->properties("style:text-properties");
            m_documentWriter->startElement("w:rPr");
            KoOdfStyleProperties properties;
            if (!parent.isEmpty()) {
                DocxStyleHelper::inheritTextStyles(&properties, parent, manager);
            }
            if (textProperties != nullptr) {
                properties.copyPropertiesFrom(*textProperties);
            }
            DocxStyleHelper::handleTextStyles(&properties, m_documentWriter);
            m_documentWriter->endElement(); // w:rPr
            m_documentWriter->endElement(); // w:style
        } else if (family == "text") {
            m_documentWriter->startElement("w:style");
            m_documentWriter->addAttribute("w:type", "character");
            m_documentWriter->addAttribute("w:styleId", style->name());
            m_documentWriter->startElement("w:name");
            QString displayName = style->displayName();
            if (displayName.isEmpty()) {
                displayName = style->name();
            }
            m_documentWriter->addAttribute("w:val", displayName);
            m_documentWriter->endElement(); // w:name
            if (!parent.isEmpty()) {
                m_documentWriter->startElement("w:basedOn");
                m_documentWriter->addAttribute("w:val", parent);
                m_documentWriter->endElement(); // w:basedOn
            }
            KoOdfStyleProperties *textProperties = style->properties("style:text-properties");
            m_documentWriter->startElement("w:rPr");
            DocxStyleHelper::handleTextStyles(textProperties, m_documentWriter);
            m_documentWriter->endElement(); // w:rPr
            m_documentWriter->endElement(); // w:style
        }
    }

    // Word regenerates entries using its built-in TOC1..TOC9 styles, not
    // arbitrary ODF template names. Retain the template's formatting there.
    for (auto it = tocStyles.cbegin(); it != tocStyles.cend(); ++it) {
        const QString name = QStringLiteral("TOC%1").arg(it.key());
        KoOdfStyle *source = manager->style(it.value(), QStringLiteral("paragraph"));
        if (!source || (name == it.value() && source->isFromStylesXml())) continue;
        m_documentWriter->startElement("w:style");
        m_documentWriter->addAttribute("w:type", "paragraph");
        m_documentWriter->addAttribute("w:styleId", name);
        m_documentWriter->startElement("w:name");
        m_documentWriter->addAttribute("w:val", QStringLiteral("toc %1").arg(it.key()));
        m_documentWriter->endElement();
        QList<KoOdfStyle *> chain;
        for (KoOdfStyle *s = source; s && chain.size() < 20; s = manager->style(s->parent(), QStringLiteral("paragraph"))) chain.prepend(s);
        KoOdfStyleProperties paragraphProperties;
        KoOdfStyleProperties textProperties;
        for (KoOdfStyle *s : chain) {
            if (auto *p = s->properties("style:paragraph-properties")) paragraphProperties.copyPropertiesFrom(*p);
            if (auto *p = s->properties("style:text-properties")) textProperties.copyPropertiesFrom(*p);
        }
        m_documentWriter->startElement("w:pPr");
        DocxStyleHelper::ParagraphExtras extras;
        if (auto *context = dynamic_cast<OdfReaderDocxContext *>(m_readerContext)) {
            extras.tabStops = context->tabStopsForStyle(it.value());
        }
        DocxStyleHelper::handleParagraphStyles(&paragraphProperties, m_documentWriter, extras);
        m_documentWriter->endElement();
        m_documentWriter->startElement("w:rPr");
        DocxStyleHelper::handleTextStyles(&textProperties, m_documentWriter);
        m_documentWriter->endElement();
        m_documentWriter->endElement();
    }
    const bool usesGridAccent = std::any_of(styles.cbegin(), styles.cend(), [](KoOdfStyle *style) {
        if (const auto *properties = style->properties("style:table-properties")) {
            return properties->attribute("calligra:docx-table-style-id") == QLatin1String("GridTable4-Accent1");
        }
        return false;
    });
    if (usesGridAccent) {
        m_documentWriter->startElement("w:style");
        m_documentWriter->addAttribute("w:type", "table");
        m_documentWriter->addAttribute("w:styleId", "GridTable4-Accent1");
        m_documentWriter->startElement("w:name");
        m_documentWriter->addAttribute("w:val", "Grid Table 4 Accent 1");
        m_documentWriter->endElement();
        const auto borders = [this](const char *element, bool header) {
            m_documentWriter->startElement(element);
            for (const char *edge : {"w:top", "w:left", "w:bottom", "w:right", "w:insideH", "w:insideV"}) {
                m_documentWriter->startElement(edge);
                const bool interior = QByteArrayView(edge).startsWith("w:inside");
                m_documentWriter->addAttribute("w:val", header && interior ? "nil" : "single");
                if (!header || !interior) {
                    m_documentWriter->addAttribute("w:sz", 4);
                    m_documentWriter->addAttribute("w:color", header ? "156082" : "45B0E1");
                    m_documentWriter->addAttribute("w:themeColor", "accent1");
                    if (!header) {
                        m_documentWriter->addAttribute("w:themeTint", "99");
                    }
                }
                m_documentWriter->endElement();
            }
            m_documentWriter->endElement();
        };
        m_documentWriter->startElement("w:tblPr");
        borders("w:tblBorders", false);
        m_documentWriter->endElement();
        for (const auto &band : {std::pair{"firstRow", "156082"}, std::pair{"band1Horz", "C1E4F5"}}) {
            const bool header = QByteArrayView(band.first) == "firstRow";
            m_documentWriter->startElement("w:tblStylePr");
            m_documentWriter->addAttribute("w:type", band.first);
            m_documentWriter->startElement("w:tcPr");
            if (header) {
                borders("w:tcBorders", true);
            }
            m_documentWriter->startElement("w:shd");
            m_documentWriter->addAttribute("w:val", "clear");
            m_documentWriter->addAttribute("w:fill", band.second);
            m_documentWriter->endElement();
            m_documentWriter->endElement();
            m_documentWriter->endElement();
        }
        m_documentWriter->endElement();
    }
    m_documentWriter->endElement(); // w:styles
}
