/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2006, 2008, 2010 Thomas Zander <zander@kde.org>
 * SPDX-FileCopyrightText: 2008 Pierre Ducroquet <pinaraf@pinaraf.info>
 * SPDX-FileCopyrightText: 2008 Sebastian Sauer <mail@dipe.org>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "KWPageStyle.h"
#include "KWPageStyle_p.h"

#include <KoColorBackground.h>
#include <KoImageCollection.h>
#include <KoOdfLoadingContext.h>
#include <KoPatternBackground.h>
#include <KoShapeSavingContext.h>
#include <KoUnit.h>
#include <KoXmlNS.h>
#include <KoXmlWriter.h>

#include <QBuffer>
#include <QColor>
#include <QImage>

KWPageStylePrivate::~KWPageStylePrivate() = default;

void KWPageStylePrivate::clear()
{
    displayName.clear();
    headerDistance = 10; // ~3mm
    footerDistance = 10;
    headerMinimumHeight = 10; // includes spacing
    footerMinimumHeight = 10; // includes spacing
    docxBodyBottomMargin.reset();
    docxHeaderOffset.reset();
    docxFooterOffset.reset();
    docxSingleColumnGap.reset();
    headers = Words::HFTypeNone;
    footers = Words::HFTypeNone;
    pageUsage = KWPageStyle::AllPages;
    restartNumberingOnAnyPage = false;
    columns.reset();
    direction = KoText::AutoDirection;
    headerDynamicSpacing = false;
    footerDynamicSpacing = false;
    firstPageHeaderDisabled = false;
    firstPageFooterDisabled = false;
    fullPageBackground.clear();
    nextStyleName.clear();
}

///////////

KWPageStyle::KWPageStyle(const QString &name, const QString &displayname)
    : d(new KWPageStylePrivate())
{
    d->name = name;
    if (!displayname.isEmpty())
        d->displayName = displayname;
}

KWPageStyle::KWPageStyle(const KWPageStyle &ps)

    = default;

KWPageStyle::KWPageStyle() = default;

bool KWPageStyle::isValid() const
{
    return d && !d->name.isEmpty();
}

KWPageStyle &KWPageStyle::operator=(const KWPageStyle &ps) = default;

KWPageStyle::~KWPageStyle() = default;

KWPageStyle::PageUsageType KWPageStyle::pageUsage() const
{
    return d ? d->pageUsage : KWPageStyle::AllPages;
}

bool KWPageStyle::restartNumberingOnAnyPage() const
{
    return d && d->restartNumberingOnAnyPage;
}

void KWPageStyle::setPageUsage(KWPageStyle::PageUsageType pageusage) const
{
    d->pageUsage = pageusage;
}

void KWPageStyle::setFooterPolicy(Words::HeaderFooterType p)
{
    d->footers = p;
}

void KWPageStyle::setHeaderPolicy(Words::HeaderFooterType p)
{
    d->headers = p;
}

KoPageLayout KWPageStyle::pageLayout() const
{
    return d->pageLayout;
}

void KWPageStyle::setPageLayout(const KoPageLayout &pageLayout)
{
    d->pageLayout = pageLayout;
}

KoColumns KWPageStyle::columns() const
{
    return d->columns;
}

void KWPageStyle::setColumns(const KoColumns &columns)
{
    d->columns = columns;
}

Words::HeaderFooterType KWPageStyle::headerPolicy() const
{
    return d->headers;
}

Words::HeaderFooterType KWPageStyle::footerPolicy() const
{
    return d->footers;
}

qreal KWPageStyle::headerDistance() const
{
    return d->headerDistance;
}

void KWPageStyle::setHeaderDistance(qreal distance)
{
    d->headerDistance = distance;
}

bool KWPageStyle::headerDynamicSpacing() const
{
    return d->headerDynamicSpacing;
}

void KWPageStyle::setHeaderDynamicSpacing(bool dynamic)
{
    d->headerDynamicSpacing = dynamic;
}

qreal KWPageStyle::headerMinimumHeight() const
{
    return d->headerMinimumHeight;
}

void KWPageStyle::setHeaderMinimumHeight(qreal height)
{
    d->headerMinimumHeight = height;
}

qreal KWPageStyle::footerMinimumHeight() const
{
    return d->footerMinimumHeight;
}

std::optional<qreal> KWPageStyle::docxBodyBottomMargin() const
{
    return d->docxBodyBottomMargin;
}

void KWPageStyle::setFooterMinimumHeight(qreal height)
{
    d->footerMinimumHeight = height;
}

qreal KWPageStyle::footerDistance() const
{
    return d->footerDistance;
}

void KWPageStyle::setFooterDistance(qreal distance)
{
    d->footerDistance = distance;
}

bool KWPageStyle::footerDynamicSpacing() const
{
    return d->footerDynamicSpacing;
}

void KWPageStyle::setFooterDynamicSpacing(bool dynamic)
{
    d->footerDynamicSpacing = dynamic;
}

bool KWPageStyle::firstPageHeaderDisabled() const
{
    return d->firstPageHeaderDisabled;
}

void KWPageStyle::setFirstPageHeaderDisabled(bool disabled)
{
    d->firstPageHeaderDisabled = disabled;
}

bool KWPageStyle::firstPageFooterDisabled() const
{
    return d->firstPageFooterDisabled;
}

void KWPageStyle::setFirstPageFooterDisabled(bool disabled)
{
    d->firstPageFooterDisabled = disabled;
}

void KWPageStyle::clear()
{
    d->clear();
}

QString KWPageStyle::name() const
{
    return d->name;
}

QString KWPageStyle::displayName() const
{
    return d->displayName;
}

QSharedPointer<KoShapeBackground> KWPageStyle::background() const
{
    return d->fullPageBackground;
}

void KWPageStyle::setBackground(QSharedPointer<KoShapeBackground> background)
{
    d->fullPageBackground = background;
}

KoGenStyle KWPageStyle::saveOdf(KoShapeSavingContext *context) const
{
    KoGenStyle pageLayout = d->pageLayout.saveOdf();
    pageLayout.setAutoStyleInStylesDotXml(true);
    pageLayout.addProperty("style:num-format", d->numberFormat);
    if (d->docxBodyBottomMargin) {
        pageLayout.addPropertyPt("calligra:docx-body-bottom-margin", *d->docxBodyBottomMargin);
    }
    if (d->restartNumberingOnAnyPage) {
        pageLayout.addProperty("calligra:restart-numbering-on-any-page", "true");
    }

    switch (d->pageUsage) {
    case LeftPages:
        pageLayout.addAttribute("style:page-usage", "left");
        break;
    case MirroredPages:
        pageLayout.addAttribute("style:page-usage", "mirrored");
        break;
    case RightPages:
        pageLayout.addAttribute("style:page-usage", "right");
        break;
    default:
        pageLayout.addAttribute("style:page-usage", "all");
        break;
    }

    // Save the page background colour or watermark image.
    if (d->fullPageBackground) {
        KoColorBackground *colorBackground = dynamic_cast<KoColorBackground *>(d->fullPageBackground.data());
        if (colorBackground) {
            pageLayout.addProperty("fo:background-color", colorBackground->color().name());
        } else if (context) {
            if (auto *pattern = dynamic_cast<KoPatternBackground *>(d->fullPageBackground.data())) {
                if (pattern->patternData()) {
                    QBuffer buffer;
                    buffer.open(QIODevice::WriteOnly);
                    KoXmlWriter writer(&buffer);
                    writer.startElement("style:background-image");
                    writer.addAttribute("xlink:href", context->imageHref(pattern->patternData()));
                    writer.addAttribute("xlink:type", "simple");
                    writer.addAttribute("xlink:show", "embed");
                    writer.addAttribute("xlink:actuate", "onLoad");
                    writer.addAttribute("style:repeat", "stretch");
                    writer.endElement();
                    pageLayout.addChildElement("style:background-image", QString::fromUtf8(buffer.buffer(), buffer.buffer().size()));
                    context->addDataCenter(pattern->imageCollection());
                }
            }
        }
    }

    // save column data
    if (d->docxHeaderOffset) {
        pageLayout.addPropertyPt("calligra:docx-header-offset", *d->docxHeaderOffset);
    }
    if (d->docxFooterOffset) {
        pageLayout.addPropertyPt("calligra:docx-footer-offset", *d->docxFooterOffset);
    }
    if (d->docxSingleColumnGap) {
        pageLayout.addPropertyPt("calligra:docx-single-column-gap", *d->docxSingleColumnGap);
    }
    d->columns.saveOdf(pageLayout);

    //<style:footnote-sep style:adjustment="left" style:width="0.5pt" style:rel-width="20%" style:line-style="solid"/>
    // writer.startElement("style:footnote-sep");
    // TODO
    // writer.addAttribute("style:adjustment",)
    // writer.addAttribute("style:width",)
    // writer.addAttribute("style:rel-width",)
    // writer.addAttribute("style:line-style",)
    // writer.endElement();

    if (headerPolicy() != Words::HFTypeNone) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        KoXmlWriter writer(&buffer);

        writer.startElement("style:header-style");
        writer.startElement("style:header-footer-properties");
        writer.addAttributePt("fo:min-height", headerMinimumHeight());
        writer.addAttributePt("fo:margin-bottom", headerDistance());
        writer.addAttribute("style:dynamic-spacing", headerDynamicSpacing());
        // TODO there are quite some more properties we want to at least preserve between load and save
        writer.endElement();
        writer.endElement();

        QString contentElement = QString::fromUtf8(buffer.buffer(), buffer.buffer().size());
        // the 1_ 2_ is needed to get the correct order
        pageLayout.addStyleChildElement("1_headerStyle", contentElement);
    }
    if (footerPolicy() != Words::HFTypeNone) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        KoXmlWriter writer(&buffer);

        writer.startElement("style:footer-style");
        writer.startElement("style:header-footer-properties");
        writer.addAttributePt("fo:min-height", footerMinimumHeight());
        writer.addAttributePt("fo:margin-top", footerDistance());
        writer.addAttribute("style:dynamic-spacing", footerDynamicSpacing());
        // TODO there are quite some more properties we want to at least preserve between load and save
        writer.endElement();
        writer.endElement();

        QString contentElement = QString::fromUtf8(buffer.buffer(), buffer.buffer().size());
        pageLayout.addStyleChildElement("2_footerStyle", contentElement);
    }

    // TODO see how we should save margins if we use the 'closest to binding' stuff.

    return pageLayout;
}

void KWPageStyle::loadOdf(KoOdfLoadingContext &context, const KoXmlElement &masterNode, const KoXmlElement &style, KoDocumentResourceManager *documentResources)
{
    d->docxBodyBottomMargin.reset();
    d->docxHeaderOffset.reset();
    d->docxFooterOffset.reset();
    d->docxSingleColumnGap.reset();
    d->restartNumberingOnAnyPage = false;
    d->pageLayout.loadOdf(style);
    KoXmlElement props = KoXml::namedItemNS(style, KoXmlNS::style, "page-layout-properties");
    if (props.isNull())
        return;
    const QString bodyBottomMargin = props.attributeNS(KoXmlNS::calligra, "docx-body-bottom-margin");
    if (!bodyBottomMargin.isEmpty()) {
        d->docxBodyBottomMargin = KoUnit::parseValue(bodyBottomMargin);
    }
    d->restartNumberingOnAnyPage = props.attributeNS(KoXmlNS::calligra, "restart-numbering-on-any-page") == QLatin1String("true");
    d->numberFormat = props.attributeNS(KoXmlNS::style, "num-format", "1");
    QString direction = props.attributeNS(KoXmlNS::style, "writing-mode", "lr-tb");
    d->direction = KoText::directionFromString(direction);

    QString pageUsage = style.attributeNS(KoXmlNS::style, "page-usage", "all");
    if (pageUsage == "left") {
        d->pageUsage = LeftPages;
    } else if (pageUsage == "mirrored") {
        d->pageUsage = MirroredPages;
    } else if (pageUsage == "right") {
        d->pageUsage = RightPages;
    } else { // "all"
        d->pageUsage = AllPages;
    }

    const auto headerOffset = props.attributeNS(KoXmlNS::calligra, "docx-header-offset");
    const auto footerOffset = props.attributeNS(KoXmlNS::calligra, "docx-footer-offset");
    if (!headerOffset.isEmpty()) {
        d->docxHeaderOffset = KoUnit::parseValue(headerOffset);
    }
    if (!footerOffset.isEmpty()) {
        d->docxFooterOffset = KoUnit::parseValue(footerOffset);
    }
    const auto singleColumnGap = props.attributeNS(KoXmlNS::calligra, "docx-single-column-gap");
    if (!singleColumnGap.isEmpty()) {
        d->docxSingleColumnGap = KoUnit::parseValue(singleColumnGap);
    }
    d->columns.loadOdf(props);

    KoXmlElement header = KoXml::namedItemNS(style, KoXmlNS::style, "header-style");
    if (!header.isNull()) {
        KoXmlElement hfprops = KoXml::namedItemNS(header, KoXmlNS::style, "header-footer-properties");
        if (!hfprops.isNull()) {
            d->headerDistance = KoUnit::parseValue(hfprops.attributeNS(KoXmlNS::fo, "margin-bottom"));
            d->headerMinimumHeight = KoUnit::parseValue(hfprops.attributeNS(KoXmlNS::fo, "min-height"));
            const QString dynamicSpacing(hfprops.attributeNS(KoXmlNS::style, "dynamic-spacing"));
            d->headerDynamicSpacing = dynamicSpacing == "true";
        }
        // TODO there are quite some more properties we want to at least preserve between load and save
    }

    KoXmlElement footer = KoXml::namedItemNS(style, KoXmlNS::style, "footer-style");
    if (!footer.isNull()) {
        KoXmlElement hfprops = KoXml::namedItemNS(footer, KoXmlNS::style, "header-footer-properties");
        if (!hfprops.isNull()) {
            d->footerDistance = KoUnit::parseValue(hfprops.attributeNS(KoXmlNS::fo, "margin-top"));
            d->footerMinimumHeight = KoUnit::parseValue(hfprops.attributeNS(KoXmlNS::fo, "min-height"));
            const QString dynamicSpacing(hfprops.attributeNS(KoXmlNS::style, "dynamic-spacing"));
            d->footerDynamicSpacing = dynamicSpacing == "true";
        }
        // TODO there are quite some more properties we want to at least preserve between load and save
    }

    // Load background picture
    KoXmlElement propBackgroundImage = KoXml::namedItemNS(props, KoXmlNS::style, "background-image");
    if (!propBackgroundImage.isNull()) {
        const QString href = propBackgroundImage.attributeNS(KoXmlNS::xlink, "href", QString());
        if (!href.isEmpty()) {
            QSharedPointer<KoPatternBackground> background = QSharedPointer<KoPatternBackground>(new KoPatternBackground(documentResources->imageCollection()));
            d->fullPageBackground = background;

            KoImageCollection *imageCollection = documentResources->imageCollection();
            if (imageCollection != nullptr) {
                KoImageData *imageData = imageCollection->createImageData(href, context.store());
                background->setPattern(imageData);
            }
            const QString repeat = propBackgroundImage.attributeNS(KoXmlNS::style, "repeat");
            if (repeat == QLatin1String("stretch")) {
                background->setRepeat(KoPatternBackground::Stretched);
            } else if (repeat == QLatin1String("no-repeat")) {
                background->setRepeat(KoPatternBackground::Original);
            } else {
                background->setRepeat(KoPatternBackground::Tiled);
            }
        }
        // TODO load another possible attributes
    }

    // Load background color
    QString backgroundColor = props.attributeNS(KoXmlNS::fo, "background-color", QString());
    if (!backgroundColor.isNull() && d->fullPageBackground == nullptr) {
        if (backgroundColor == "transparent") {
            d->fullPageBackground.clear();
        } else {
            d->fullPageBackground = QSharedPointer<KoShapeBackground>(new KoColorBackground(QColor(backgroundColor)));
        }
    }

    // Load next master-page style name
    d->nextStyleName = masterNode.attributeNS(KoXmlNS::style, "next-style-name", QString());
}

QString KWPageStyle::nextStyleName() const
{
    return d->nextStyleName;
}

void KWPageStyle::setNextStyleName(const QString &nextStyleName)
{
    d->nextStyleName = nextStyleName;
}

KoText::Direction KWPageStyle::direction() const
{
    return d->direction;
}

void KWPageStyle::setDirection(KoText::Direction direction)
{
    d->direction = direction;
}

bool KWPageStyle::operator==(const KWPageStyle &other) const
{
    bool equals = d == other.d;
    return equals;
}

KWPageStylePrivate *KWPageStyle::priv()
{
    return d.data();
}

const KWPageStylePrivate *KWPageStyle::priv() const
{
    return d.data();
}

uint KWPageStyle::hash() const
{
    return ((uint)d) + 1;
}

bool KWPageStyle::isPageSpread() const
{
    return d->pageLayout.leftMargin < 0;
}

uint qHash(const KWPageStyle &style)
{
    return style.hash();
}

void KWPageStyle::detach(const QString &newName, const QString &displayName)
{
    d->fullPageBackground.clear();
    d.detach();
    d->name = newName;
    d->displayName = displayName;
}
