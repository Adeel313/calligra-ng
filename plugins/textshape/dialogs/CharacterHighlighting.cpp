/* This file is part of the KDE project
   SPDX-FileCopyrightText: 2001, 2002 Montel Laurent <lmontel@mandrakesoft.com>
   SPDX-FileCopyrightText: 2006-2007 Thomas Zander <zander@kde.org>
   SPDX-FileCopyrightText: 2009 Pierre Stirnweiss <pstirnweiss@googlemail.com>
   SPDX-FileCopyrightText: 2011 Mojtaba Shahi Senobari <mojtaba.shahi3000@gmail.com>

   SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "CharacterHighlighting.h"

#include <KoCharacterStyle.h>
#include <KoIcon.h>
#include <KoText.h>

#include <QFontDatabase>
#include <QFontComboBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QStringList>
#include <QTextCharFormat>
#include <QVBoxLayout>

enum Position {
    Normal,
    Superscript,
    Subscript,
    Custom
};

CharacterHighlighting::CharacterHighlighting(QWidget *parent)
    : QWidget(parent)
{
    widget.setupUi(this);

    m_fontFamily = new QFontComboBox(this);
    m_fontFamily->setFontFilters(QFontComboBox::ScalableFonts);
    m_fontSize = new QDoubleSpinBox(this);
    m_fontSize->setRange(1, 999);
    m_bold = new QCheckBox(i18n("Bold"), this);
    m_italic = new QCheckBox(i18n("Italic"), this);
    auto *fontOptions = new QFormLayout;
    fontOptions->addRow(i18n("Font family:"), m_fontFamily);
    fontOptions->addRow(i18n("Size (pt):"), m_fontSize);
    fontOptions->addRow(m_bold, m_italic);
    widget.fontLayout->addLayout(fontOptions, 0, 0);

    widget.capitalizationList->addItems(capitalizationList());
    widget.underlineStyle->addItems(KoText::underlineTypeList());
    widget.underlineLineStyle->addItems(KoText::underlineStyleList());

    widget.positionList->addItems(fontLayoutPositionList());

    widget.strikethroughType->addItems(
        KoText::underlineTypeList()); // TODO make KoText consistent: either add strikethroughTypeList, or change from underlineTypeList to lineTypeList
    widget.strikethroughLineStyle->addItems(KoText::underlineStyleList()); // TODO idem

    connect(widget.underlineStyle, &QComboBox::activated, this, &CharacterHighlighting::underlineTypeChanged);
    connect(widget.underlineLineStyle, &QComboBox::activated, this, &CharacterHighlighting::underlineStyleChanged);
    connect(widget.underlineColor, &KColorButton::changed, this, &CharacterHighlighting::underlineColorChanged);

    connect(widget.strikethroughType, &QComboBox::activated, this, &CharacterHighlighting::strikethroughTypeChanged);
    connect(widget.strikethroughLineStyle, &QComboBox::activated, this, &CharacterHighlighting::strikethroughStyleChanged);
    connect(widget.strikethroughColor, &KColorButton::changed, this, &CharacterHighlighting::strikethroughColorChanged);

    connect(widget.capitalizationList, &QComboBox::activated, this, &CharacterHighlighting::capitalisationChanged);

    connect(widget.positionList, &QComboBox::activated, this, &CharacterHighlighting::positionChanged);

    const auto updateFont = [this] {
        Q_EMIT fontChanged(selectedFont());
        Q_EMIT charStyleChanged();
    };
    connect(m_fontFamily, &QFontComboBox::currentFontChanged, this, updateFont);
    connect(m_fontSize, &QDoubleSpinBox::valueChanged, this, updateFont);
    connect(m_bold, &QCheckBox::toggled, this, updateFont);
    connect(m_italic, &QCheckBox::toggled, this, updateFont);

    const QIcon clearIcon = koIcon("edit-clear");
    widget.resetTextColor->setIcon(clearIcon);
    widget.resetBackground->setIcon(clearIcon);
    connect(widget.textColor, &KColorButton::changed, this, QOverload<>::of(&CharacterHighlighting::textColorChanged));
    connect(widget.backgroundColor, &KColorButton::changed, this, QOverload<>::of(&CharacterHighlighting::backgroundColorChanged));
    connect(widget.resetTextColor, &QAbstractButton::clicked, this, &CharacterHighlighting::clearTextColor);
    connect(widget.resetBackground, &QAbstractButton::clicked, this, &CharacterHighlighting::clearBackgroundColor);
    connect(widget.enableText, &QAbstractButton::toggled, this, &CharacterHighlighting::textToggled);
    connect(widget.enableBackground, &QAbstractButton::toggled, this, &CharacterHighlighting::backgroundToggled);
}

QFont CharacterHighlighting::selectedFont() const
{
    QFont font = m_initialFont;
    font.setFamily(m_fontFamily->currentFont().family());
    font.setPointSizeF(m_fontSize->value());
    if (font.bold() != m_bold->isChecked()) {
        font.setBold(m_bold->isChecked());
    }
    if (font.italic() != m_italic->isChecked()) {
        font.setItalic(m_italic->isChecked());
    }
    return font;
}

KoCharacterStyle::LineType CharacterHighlighting::indexToLineType(int index)
{
    KoCharacterStyle::LineType lineType;
    switch (index) {
    case 1:
        lineType = KoCharacterStyle::SingleLine;
        break;
    case 2:
        lineType = KoCharacterStyle::DoubleLine;
        break;
    case 0:
    default:
        lineType = KoCharacterStyle::NoLineType;
        break;
    }
    return lineType;
}

KoCharacterStyle::LineStyle CharacterHighlighting::indexToLineStyle(int index)
{
    KoCharacterStyle::LineStyle lineStyle;
    switch (index) {
    case 1:
        lineStyle = KoCharacterStyle::DashLine;
        break;
    case 2:
        lineStyle = KoCharacterStyle::DottedLine;
        break;
    case 3:
        lineStyle = KoCharacterStyle::DotDashLine;
        break;
    case 4:
        lineStyle = KoCharacterStyle::DotDotDashLine;
        break;
    case 5:
        lineStyle = KoCharacterStyle::WaveLine;
        break;
    case 0:
    default:
        lineStyle = KoCharacterStyle::SolidLine;
        break;
    }
    return lineStyle;
}

int CharacterHighlighting::lineTypeToIndex(KoCharacterStyle::LineType type)
{
    int index;
    switch (type) {
    case KoCharacterStyle::NoLineType:
        index = 0;
        break;
    case KoCharacterStyle::SingleLine:
        index = 1;
        break;
    case KoCharacterStyle::DoubleLine:
        index = 2;
        break;
    default:
        index = 0;
        break;
    }
    return index;
}

int CharacterHighlighting::lineStyleToIndex(KoCharacterStyle::LineStyle type)
{
    int index;
    switch (type) {
    case KoCharacterStyle::SolidLine:
        index = 0;
        break;
    case KoCharacterStyle::DashLine:
        index = 1;
        break;
    case KoCharacterStyle::DottedLine:
        index = 2;
        break;
    case KoCharacterStyle::DotDashLine:
        index = 3;
        break;
    case KoCharacterStyle::DotDotDashLine:
        index = 4;
        break;
    case KoCharacterStyle::WaveLine:
        index = 5;
        break;
    default:
        index = 0;
        break;
    }
    return index;
}

void CharacterHighlighting::capitalisationChanged(int item)
{
    switch (item) {
    case 0:
        Q_EMIT capitalizationChanged(QFont::MixedCase);
        break;
    case 1:
        Q_EMIT capitalizationChanged(QFont::SmallCaps);
        break;
    case 2:
        Q_EMIT capitalizationChanged(QFont::AllUppercase);
        break;
    case 3:
        Q_EMIT capitalizationChanged(QFont::AllLowercase);
        break;
    case 4:
        Q_EMIT capitalizationChanged(QFont::Capitalize);
        break;
    }
    m_capitalizationInherited = false;
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::positionChanged(int item)
{
    Q_UNUSED(item);
    m_positionInherited = false;
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::underlineTypeChanged(int item)
{
    widget.underlineLineStyle->setEnabled(item > 0);
    widget.underlineColor->setEnabled(item > 0);
    m_underlineInherited = false;
    Q_EMIT underlineChanged(indexToLineType(item), indexToLineStyle(widget.underlineLineStyle->currentIndex()), widget.underlineColor->color());
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::underlineStyleChanged(int item)
{
    if (widget.underlineStyle->currentIndex())
        Q_EMIT underlineChanged(indexToLineType(widget.underlineStyle->currentIndex()), indexToLineStyle(item), widget.underlineColor->color());
    m_underlineInherited = false;
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::underlineColorChanged(QColor color)
{
    if (widget.underlineStyle->currentIndex())
        Q_EMIT underlineChanged(indexToLineType(widget.underlineStyle->currentIndex()), indexToLineStyle(widget.underlineLineStyle->currentIndex()), color);
    m_underlineInherited = false;
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::strikethroughTypeChanged(int item)
{
    widget.strikethroughLineStyle->setEnabled(item > 0);
    widget.strikethroughColor->setEnabled(item > 0);
    m_strikeoutInherited = false;
    Q_EMIT strikethroughChanged(indexToLineType(item), indexToLineStyle(widget.strikethroughLineStyle->currentIndex()), widget.strikethroughColor->color());
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::strikethroughStyleChanged(int item)
{
    if (widget.strikethroughType->currentIndex())
        Q_EMIT strikethroughChanged(indexToLineType(widget.strikethroughType->currentIndex()), indexToLineStyle(item), widget.strikethroughColor->color());
    m_strikeoutInherited = false;
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::strikethroughColorChanged(QColor color)
{
    if (widget.strikethroughType->currentIndex())
        Q_EMIT strikethroughChanged(indexToLineType(widget.strikethroughType->currentIndex()),
                                    indexToLineStyle(widget.strikethroughLineStyle->currentIndex()),
                                    color);
    m_strikeoutInherited = false;
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::backgroundColorChanged()
{
    m_backgroundColorReset = false;
    m_backgroundColorChanged = true;
    if (widget.enableBackground->isChecked() && widget.backgroundColor->color().isValid())
        Q_EMIT backgroundColorChanged(widget.backgroundColor->color());
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::textColorChanged()
{
    m_textColorReset = false;
    m_textColorChanged = true;
    if (widget.enableText->isChecked() && widget.textColor->color().isValid())
        Q_EMIT textColorChanged(widget.textColor->color());
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::textToggled(bool state)
{
    widget.textColor->setEnabled(state);
    widget.resetTextColor->setEnabled(state);
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::backgroundToggled(bool state)
{
    widget.backgroundColor->setEnabled(state);
    widget.resetBackground->setEnabled(state);
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::clearTextColor()
{
    widget.textColor->setColor(widget.textColor->defaultColor());
    m_textColorReset = true;
    Q_EMIT textColorChanged(QColor(Qt::black));
    Q_EMIT charStyleChanged();
}

void CharacterHighlighting::clearBackgroundColor()
{
    widget.backgroundColor->setColor(widget.backgroundColor->defaultColor());
    m_backgroundColorReset = true;
    Q_EMIT backgroundColorChanged(QColor(Qt::transparent));
    Q_EMIT charStyleChanged();
}

QStringList CharacterHighlighting::capitalizationList()
{
    QStringList lst;
    lst << i18n("Normal");
    lst << i18n("Small Caps");
    lst << i18n("Uppercase");
    lst << i18n("Lowercase");
    lst << i18n("Capitalize");
    return lst;
}

QStringList CharacterHighlighting::fontLayoutPositionList()
{
    QStringList lst;
    lst << i18n("Normal");
    lst << i18n("Superscript");
    lst << i18n("Subscript");
    return lst;
}
void CharacterHighlighting::setDisplay(KoCharacterStyle *style, bool directFormattingMode)
{
    if (style == nullptr)
        return;

    QFont font = style->font();
    QFontDatabase dbase;
    QStringList availableStyles = dbase.styles(font.family());
    if (font.italic() && !(availableStyles.contains(QString("Italic"))) && availableStyles.contains(QString("Oblique")))
        font.setStyle(QFont::StyleOblique);
    const QSignalBlocker familyBlocker(m_fontFamily);
    const QSignalBlocker sizeBlocker(m_fontSize);
    const QSignalBlocker boldBlocker(m_bold);
    const QSignalBlocker italicBlocker(m_italic);
    m_fontFamily->setCurrentFont(font);
    m_fontSize->setValue(font.pointSizeF() > 0 ? font.pointSizeF() : 12);
    m_bold->setChecked(font.bold());
    m_italic->setChecked(font.italic());
    m_initialFont = font;
    m_initialFont = selectedFont();

    m_positionInherited = !style->hasProperty(QTextFormat::TextVerticalAlignment);
    switch (style->verticalAlignment()) {
    case QTextCharFormat::AlignSuperScript:
        widget.positionList->setCurrentIndex(1);
        break;
    case QTextCharFormat::AlignSubScript:
        widget.positionList->setCurrentIndex(2);
        break;
    default:
        // TODO check if its custom instead.
        widget.positionList->setCurrentIndex(0);
    }

    m_underlineInherited = directFormattingMode
        || (!style->hasProperty(KoCharacterStyle::UnderlineStyle) && !style->hasProperty(KoCharacterStyle::UnderlineType)
            && !style->hasProperty(QTextFormat::TextUnderlineColor));
    m_strikeoutInherited = directFormattingMode
        || (!style->hasProperty(KoCharacterStyle::StrikeOutStyle) && !style->hasProperty(KoCharacterStyle::StrikeOutType)
            && !style->hasProperty(KoCharacterStyle::StrikeOutColor));
    m_capitalizationInherited = directFormattingMode || !style->hasProperty(QTextFormat::FontCapitalization);

    // set the underline up
    widget.underlineStyle->setCurrentIndex(1);
    widget.underlineLineStyle->setCurrentIndex(lineStyleToIndex(style->underlineStyle()));
    widget.underlineStyle->setCurrentIndex(lineTypeToIndex(style->underlineType()));
    widget.underlineColor->setColor(style->underlineColor());

    // set the strikethrough up
    widget.strikethroughType->setCurrentIndex(1);
    widget.strikethroughLineStyle->setCurrentIndex(lineStyleToIndex(style->strikeOutStyle()));
    widget.strikethroughType->setCurrentIndex(lineTypeToIndex(style->strikeOutType()));
    widget.strikethroughColor->setColor(style->strikeOutColor());

    // Now set the capitalisation
    switch (style->fontCapitalization()) {
    case QFont::MixedCase:
        widget.capitalizationList->setCurrentIndex(0);
        break;
    case QFont::SmallCaps:
        widget.capitalizationList->setCurrentIndex(1);
        break;
    case QFont::AllUppercase:
        widget.capitalizationList->setCurrentIndex(2);
        break;
    case QFont::AllLowercase:
        widget.capitalizationList->setCurrentIndex(3);
        break;
    case QFont::Capitalize:
        widget.capitalizationList->setCurrentIndex(4);
        break;
    default:
        widget.capitalizationList->setCurrentIndex(0);
        break;
    }

    // Set font decoration display
    m_textColorChanged = false;
    m_textColorReset = !style->hasProperty(QTextFormat::ForegroundBrush);
    widget.enableText->setChecked(m_textColorReset);
    if (style->foreground().style() == Qt::NoBrush) {
        widget.textColor->setColor(widget.textColor->defaultColor());
    } else {
        widget.textColor->setColor(style->foreground().color());
    }

    m_backgroundColorChanged = false;
    m_backgroundColorReset = !style->hasProperty(QTextFormat::BackgroundBrush);
    widget.enableBackground->setChecked(m_backgroundColorReset);
    if (style->background().style() == Qt::NoBrush) {
        widget.backgroundColor->setColor(widget.backgroundColor->defaultColor());
    } else {
        widget.backgroundColor->setColor(style->background().color());
    }
}

void CharacterHighlighting::save(KoCharacterStyle *style)
{
    if (style == nullptr)
        return;

    const auto font = selectedFont();
    if (font.family() != m_initialFont.family()) {
        style->setFontFamily(font.family());
    }
    if (font.pointSizeF() != m_initialFont.pointSizeF()) {
        style->setFontPointSize(font.pointSizeF());
    }
    if (font.weight() != m_initialFont.weight()) {
        style->setFontWeight(font.weight());
    }
    if (font.italic() != m_initialFont.italic()) {
        style->setFontItalic(font.italic());
    }

    if (!m_underlineInherited) {
        style->setUnderlineStyle(indexToLineStyle(widget.underlineLineStyle->currentIndex()));
        style->setUnderlineColor(widget.underlineColor->color());
        style->setUnderlineType(indexToLineType(widget.underlineStyle->currentIndex()));
        if (widget.underlineStyle->currentIndex() == 0) {
            style->setUnderlineStyle(KoCharacterStyle::NoLineStyle);
        }
    }

    if (!m_strikeoutInherited) {
        style->setStrikeOutStyle(indexToLineStyle(widget.strikethroughLineStyle->currentIndex()));
        style->setStrikeOutColor(widget.strikethroughColor->color());
        style->setStrikeOutType(indexToLineType(widget.strikethroughType->currentIndex()));
        if (widget.strikethroughType->currentIndex() == 0) {
            style->setStrikeOutStyle(KoCharacterStyle::NoLineStyle);
        }
    }

    if (!m_capitalizationInherited) {
        if (widget.capitalizationList->currentIndex() == 0)
            style->setFontCapitalization(QFont::MixedCase);
        else if (widget.capitalizationList->currentIndex() == 1)
            style->setFontCapitalization(QFont::SmallCaps);
        else if (widget.capitalizationList->currentIndex() == 2)
            style->setFontCapitalization(QFont::AllUppercase);
        else if (widget.capitalizationList->currentIndex() == 3)
            style->setFontCapitalization(QFont::AllLowercase);
        else if (widget.capitalizationList->currentIndex() == 4)
            style->setFontCapitalization(QFont::Capitalize);
    }

    if (!m_positionInherited) {
        QTextCharFormat::VerticalAlignment va;
        if (widget.positionList->currentIndex() == 0)
            va = QTextCharFormat::AlignNormal;
        else if (widget.positionList->currentIndex() == 2)
            va = QTextCharFormat::AlignSubScript;
        else if (widget.positionList->currentIndex() == 1)
            va = QTextCharFormat::AlignSuperScript;
        else
            va = QTextCharFormat::AlignNormal;
        style->setVerticalAlignment(va);
    }

    if (widget.enableBackground->isChecked() && m_backgroundColorReset)
        style->setBackground(QBrush(Qt::NoBrush));
    else if (widget.enableBackground->isChecked() && m_backgroundColorChanged)
        style->setBackground(QBrush(widget.backgroundColor->color()));
    if (widget.enableText->isChecked() && m_textColorReset)
        style->setForeground(QBrush(Qt::NoBrush));
    else if (widget.enableText->isChecked() && m_textColorChanged)
        style->setForeground(QBrush(widget.textColor->color()));
}
