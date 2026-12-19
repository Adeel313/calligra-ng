/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2007, 2008, 2010 Thomas Zander <zander@kde.org>
 * SPDX-FileCopyrightText: 2009-2010 C. Boemann <cbo@boemann.dk>
 * SPDX-FileCopyrightText: 2011-2012 Pierre Stirnweiss <pstirnweiss@googlemail.com>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "SimpleCharacterWidget.h"
#include "WordsHomeControls.h"
#include "../FontSizeAction.h"
#include <QCoreApplication>
#include "../commands/ChangeListCommand.h"
#include "DockerStylesComboModel.h"
#include "StylesDelegate.h"
#include "StylesModel.h"
#include "TextTool.h"
#include <KoStyleThumbnailer.h>
#include <KoRibbonLayout.h>

#include <KoCharacterStyle.h>
#include <KoInlineTextObjectManager.h>
#include <KoParagraphStyle.h>
#include <KoStyleManager.h>
#include <KoTextBlockData.h>
#include <KoTextDocumentLayout.h>
#include <KoZoomHandler.h>
#include <QAction>
#include <kselectaction.h>

#include <QDebug>

#include <QComboBox>
#include <QLocale>
#include <QTextLayout>

SimpleCharacterWidget::SimpleCharacterWidget(TextTool *tool, QWidget *parent)
    : QWidget(parent)
    , m_styleManager(nullptr)
    , m_blockSignals(false)
    , m_comboboxHasBidiItems(false)
    , m_tool(tool)
    , m_thumbnailer(new KoStyleThumbnailer())
    , m_stylesModel(new StylesModel(nullptr, StylesModel::CharacterStyle))
    , m_sortedStylesModel(new DockerStylesComboModel())
    , m_stylesDelegate(nullptr)
{
    widget.setupUi(this);
    // The character-style picker duplicates the paragraph style control on
    // the Home tab and exposes mostly internal footnote/endnote styles.
    widget.characterStyleCombo->hide();
    widget.bold->setDefaultAction(tool->action("format_bold"));
    widget.italic->setDefaultAction(tool->action("format_italic"));
    widget.strikeOut->setDefaultAction(tool->action("format_strike"));
    widget.underline->setDefaultAction(tool->action("format_underline"));
    widget.textColor->setDefaultAction(tool->action("format_textcolor"));
    widget.backgroundColor->setDefaultAction(tool->action("format_backgroundcolor"));
    widget.superscript->setDefaultAction(tool->action("format_super"));
    widget.subscript->setDefaultAction(tool->action("format_sub"));
    widget.moreOptions->setText("...");
    widget.moreOptions->setToolTip(i18n("Change font format"));
    connect(widget.moreOptions, &QAbstractButton::clicked, tool->action("format_font"), &QAction::trigger);

    connect(widget.bold, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.italic, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.strikeOut, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.underline, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.textColor, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.backgroundColor, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.superscript, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.subscript, &QAbstractButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);

    QWidgetAction *fontFamilyAction = qobject_cast<QWidgetAction *>(tool->action("format_fontfamily"));
    QComboBox *family = fontFamilyAction ? qobject_cast<QComboBox *>(fontFamilyAction->requestWidget(this)) : 0;
    if (family) { // kdelibs 4.1 didn't return anything here.
        widget.fontsFrame->addWidget(family, 0, 0);
        connect(family, &QComboBox::activated, this, &SimpleCharacterWidget::doneWithFocus);
        connect(family, &QComboBox::activated, this, &SimpleCharacterWidget::fontFamilyActivated);
    }
    QWidgetAction *fontSizeAction = qobject_cast<QWidgetAction *>(tool->action("format_fontsize"));
    QComboBox *size = fontSizeAction ? qobject_cast<QComboBox *>(fontSizeAction->requestWidget(this)) : 0;
    if (size) { // kdelibs 4.1 didn't return anything here.
        widget.fontsFrame->addWidget(size, 0, 1);
        connect(size, &QComboBox::activated, this, &SimpleCharacterWidget::doneWithFocus);
        connect(size, &QComboBox::activated, this, &SimpleCharacterWidget::fontSizeActivated);
        QDoubleValidator *validator = new QDoubleValidator(2, 999, 1, size);
        size->setValidator(validator);
    }

    widget.fontsFrame->setColumnStretch(0, 1);

    m_stylesModel->setStyleThumbnailer(m_thumbnailer);
    widget.characterStyleCombo->setStylesModel(m_sortedStylesModel);
    connect(widget.characterStyleCombo,
            QOverload<const QModelIndex &>::of(&StylesCombo::selected),
            this,
            QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
    connect(widget.characterStyleCombo, &StylesCombo::newStyleRequested, this, &SimpleCharacterWidget::newStyleRequested);
    connect(widget.characterStyleCombo, &StylesCombo::newStyleRequested, this, &SimpleCharacterWidget::doneWithFocus);
    connect(widget.characterStyleCombo, &StylesCombo::showStyleManager, this, &SimpleCharacterWidget::slotShowStyleManager);

    m_sortedStylesModel->setStylesModel(m_stylesModel);
}

SimpleCharacterWidget::~SimpleCharacterWidget()
{
    // the model is set on the comboBox which takes ownership
    delete m_thumbnailer;
}

void SimpleCharacterWidget::configureRibbon()
{
    setObjectName(QStringLiteral("ribbonFontGroup"));
    const bool words = QCoreApplication::applicationName().contains(QLatin1String("words"), Qt::CaseInsensitive);
    if (QCoreApplication::applicationName().contains(QLatin1String("stage"), Qt::CaseInsensitive)
        || words) {
        widget.characterStyleCombo->hide();
    }
    widget.SpecialSpacer->hide();
    widget.gridLayout->setContentsMargins(0, 0, 0, 0);
    widget.gridLayout->setSpacing(2);
    constexpr int emphasisColumns = 6;
    if (words) {
        // Match Paragraph's regular icon cells; color dropdowns retain their
        // larger size hints to leave room for the menu arrows.
        for (int column = 0; column < emphasisColumns; ++column) {
            widget.gridLayout->setColumnMinimumWidth(column, 28);
        }
    }
    // In Words, grow and shrink follow the color controls on the third row.
    int growColumn = words ? 2 : 8;
    for (const auto &entry : {qMakePair(QStringLiteral("fontsizeup"), QStringLiteral("A+")),
                              qMakePair(QStringLiteral("fontsizedown"), QStringLiteral("A−"))}) {
        auto *button = new QToolButton(this);
        QAction *action = m_tool->action(entry.first);
        button->setDefaultAction(action);
        button->setText(entry.second);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setMinimumWidth(button->fontMetrics().horizontalAdvance(entry.second) + 16);
        const QString compactText = entry.second;
        connect(action, &QAction::changed, button, [button, compactText] { button->setText(compactText); });
        button->setAutoRaise(true);
        widget.gridLayout->addWidget(button, 2, growColumn++);
        connect(button, &QToolButton::clicked, this, &SimpleCharacterWidget::doneWithFocus);
    }
    if (auto *family = qobject_cast<QComboBox *>(widget.fontsFrame->itemAtPosition(0, 0)->widget())) {
        family->setMinimumWidth(words ? 160 : 220);
        family->setMaximumWidth(words ? QWIDGETSIZE_MAX : 320);
    }
    if (auto *size = qobject_cast<QComboBox *>(widget.fontsFrame->itemAtPosition(0, 1)->widget())) {
        size->setMinimumWidth(qMax(64, size->minimumSizeHint().width()));
        if (words) {
            size->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        }
    }
    // Keep emphasis and scripts together, with colors on the next row in Words.
    const QList<QToolButton *> buttons = {widget.bold, widget.italic, widget.underline, widget.strikeOut,
                                         widget.subscript, widget.superscript, widget.textColor, widget.backgroundColor};
    for (QToolButton *button : buttons) {
        widget.gridLayout->removeWidget(button);
    }
    for (int i = 0; i < buttons.size(); ++i) {
        KoRibbonLayout::configureButton(buttons[i], Qt::ToolButtonIconOnly);
        const bool emphasis = words && i < emphasisColumns;
        const int column = words && !emphasis ? i - emphasisColumns : i;
        widget.gridLayout->addWidget(buttons[i], emphasis ? 1 : 2, column);
    }
    widget.moreOptions->setText(QStringLiteral("↘"));
    widget.moreOptions->setAccessibleName(i18n("Font dialog"));
    if (words) {
        widget.gridLayout->removeWidget(widget.moreOptions);
        widget.gridLayout->addWidget(widget.moreOptions, 2, growColumn);
        for (QToolButton *button : findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly)) {
            if (button != widget.moreOptions && !buttons.contains(button)) {
                button->setMinimumSize(28, 28);
            } else if (buttons.contains(button)) {
                KoRibbonLayout::configureHomeButton(button);
            }
        }
    }
    setMinimumWidth(260);
    if (QCoreApplication::applicationName().contains(QLatin1String("stage"), Qt::CaseInsensitive)
        || words) {
        // A widget container prevents the fixed-width icon columns below
        // from compressing the font family's nested layout.
        widget.gridLayout->removeItem(widget.fontsFrame);
        widget.fontsFrame->setParent(nullptr);
        auto *fields = new QWidget(this);
        fields->setLayout(widget.fontsFrame);
        widget.fontsFrame->setContentsMargins(0, 0, 0, 0);
        fields->setMinimumSize(widget.fontsFrame->minimumSize());
        widget.gridLayout->addWidget(fields, 0, 0, 1, words ? emphasisColumns : 11);
    }
    // An explicit minimum smaller than the layout's minimum lets the parent
    // compress this group and overlap its buttons, even with wider columns.
    if (words) {
        setMinimumWidth(layout()->minimumSize().width());
        auto *family = qobject_cast<QComboBox *>(widget.fontsFrame->itemAtPosition(0, 0)->widget());
        auto *size = qobject_cast<QComboBox *>(widget.fontsFrame->itemAtPosition(0, 1)->widget());
        auto *familyAction = qobject_cast<KSelectAction *>(m_tool->action("format_fontfamily"));
        auto *sizeAction = qobject_cast<FontSizeAction *>(m_tool->action("format_fontsize"));
        installWordsHomeFormatting(this, widget.gridLayout,
            {family, i18n("Font Family"), [this, familyAction](const QString &value) {
                if (familyAction->isEnabled()) {
                    Q_EMIT familyAction->textTriggered(value);
                    Q_EMIT doneWithFocus();
                }
            }},
            {size, i18n("Font Size"), [this, sizeAction](const QString &value) {
                bool valid = false;
                qreal pointSize = QLocale().toDouble(value, &valid);
                if (!valid) {
                    pointSize = value.toDouble(&valid);
                }
                if (valid && pointSize >= 2 && pointSize <= 999 && sizeAction->isEnabled()) {
                    Q_EMIT sizeAction->fontSizeChanged(pointSize);
                    Q_EMIT doneWithFocus();
                }
            }});
    }
}

void SimpleCharacterWidget::setStyleManager(KoStyleManager *sm)
{
    Q_ASSERT(sm);
    if (!sm || m_styleManager == sm) {
        return;
    }
    if (m_styleManager) {
        disconnect(m_styleManager, &KoStyleManager::characterStyleApplied, this, &SimpleCharacterWidget::slotCharacterStyleApplied);
    }
    m_styleManager = sm;
    // we want to disconnect this before setting the stylemanager. Populating the model apparently selects the first inserted item. We don't want this to
    // actually set a new style.
    disconnect(widget.characterStyleCombo,
               QOverload<const QModelIndex &>::of(&StylesCombo::selected),
               this,
               QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
    m_stylesModel->setStyleManager(sm);
    m_sortedStylesModel->setStyleManager(sm);
    connect(widget.characterStyleCombo,
            QOverload<const QModelIndex &>::of(&StylesCombo::selected),
            this,
            QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
    connect(m_styleManager, &KoStyleManager::characterStyleApplied, this, &SimpleCharacterWidget::slotCharacterStyleApplied);
}

void SimpleCharacterWidget::setInitialUsedStyles(QVector<int> list)
{
    m_sortedStylesModel->setInitialUsedStyles(list);
}

void SimpleCharacterWidget::setCurrentFormat(const QTextCharFormat &format, const QTextCharFormat &refBlockCharFormat)
{
    if (!m_styleManager || format == m_currentCharFormat) {
        return;
    }
    m_currentCharFormat = format;

    KoCharacterStyle *style(m_styleManager->characterStyle(m_currentCharFormat.intProperty(KoCharacterStyle::StyleId)));
    bool useParagraphStyle = false;
    if (!style) {
        style = static_cast<KoCharacterStyle *>(m_styleManager->paragraphStyle(m_currentCharFormat.intProperty(KoParagraphStyle::StyleId)));
        useParagraphStyle = true;
    }
    if (style) {
        bool unchanged = true;
        QTextCharFormat comparisonFormat = refBlockCharFormat;
        style->applyStyle(comparisonFormat);
        // Here we are making quite a few assumptions:
        // i. we can set the "ensured" properties on a blank charFormat. These corresponds to Qt default. We are not creating false positive (ie. different
        // styles showing as identical). ii. a property whose toBool returns as false is identical to an unset property (this is done through the
        // clearUnsetProperties method)
        style->ensureMinimalProperties(comparisonFormat);
        style->ensureMinimalProperties(m_currentCharFormat);
        clearUnsetProperties(comparisonFormat);
        clearUnsetProperties(m_currentCharFormat);
        if (m_currentCharFormat.properties().count() != comparisonFormat.properties().count()) {
            unchanged = false;
        } else {
            foreach (int property, m_currentCharFormat.properties().keys()) {
                if (m_currentCharFormat.property(property) != comparisonFormat.property(property)) {
                    unchanged = false;
                }
            }
        }
        disconnect(widget.characterStyleCombo,
                   QOverload<const QModelIndex &>::of(&StylesCombo::selected),
                   this,
                   QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
        // TODO, this is very brittle index 1 is because index 0 is the title. The proper solution to that would be for the "None" style to have a styleId which
        // does not get applied on the text, but can be used in the ui
        widget.characterStyleCombo->setCurrentIndex((useParagraphStyle) ? 1 : m_sortedStylesModel->indexOf(style).row());
        widget.characterStyleCombo->setStyleIsOriginal(unchanged);
        widget.characterStyleCombo->slotUpdatePreview();
        connect(widget.characterStyleCombo,
                QOverload<const QModelIndex &>::of(&StylesCombo::selected),
                this,
                QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
    }
}

void SimpleCharacterWidget::clearUnsetProperties(QTextFormat &format)
{
    foreach (int property, format.properties().keys()) {
        if (!format.property(property).toBool()) {
            format.clearProperty(property);
        }
    }
}

void SimpleCharacterWidget::fontFamilyActivated(int index)
{
    /**
     * Hack:
     *
     * Selecting a font that is already selected in the combobox
     * will not trigger the action, so we help it on the way by
     * manually triggering it here if that happens.
     */
    if (index == m_lastFontFamilyIndex) {
        KSelectAction *action = qobject_cast<KSelectAction *>(m_tool->action("format_fontfamily"));
        if (action->currentAction())
            action->currentAction()->trigger();
    }
    m_lastFontFamilyIndex = index;
}

void SimpleCharacterWidget::fontSizeActivated(int index)
{
    /**
     * Hack:
     *
     * Selecting a font size that is already selected in the
     * combobox will not trigger the action, so we help it on
     * the way by manually triggering it here if that happens.
     */
    if (index == m_lastFontSizeIndex) {
        KSelectAction *action = qobject_cast<KSelectAction *>(m_tool->action("format_fontsize"));
        action->currentAction()->trigger();
    }
    m_lastFontSizeIndex = index;
}

void SimpleCharacterWidget::setCurrentBlockFormat(const QTextBlockFormat &format)
{
    if (format == m_currentBlockFormat)
        return;
    m_currentBlockFormat = format;

    m_stylesModel->setCurrentParagraphStyle(format.intProperty(KoParagraphStyle::StyleId));
    disconnect(widget.characterStyleCombo,
               QOverload<const QModelIndex &>::of(&StylesCombo::selected),
               this,
               QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
    widget.characterStyleCombo->slotUpdatePreview();
    connect(widget.characterStyleCombo,
            QOverload<const QModelIndex &>::of(&StylesCombo::selected),
            this,
            QOverload<const QModelIndex &>::of(&SimpleCharacterWidget::styleSelected));
}

void SimpleCharacterWidget::styleSelected(int index)
{
    KoCharacterStyle *charStyle = m_styleManager->characterStyle(m_sortedStylesModel->index(index, 0, QModelIndex()).internalId());

    // if the selected item correspond to a null characterStyle, send the null pointer. the tool should set the characterStyle as per paragraph
    Q_EMIT characterStyleSelected(charStyle);
    Q_EMIT doneWithFocus();
}

void SimpleCharacterWidget::styleSelected(const QModelIndex &index)
{
    if (!index.isValid()) {
        Q_EMIT doneWithFocus();
        return;
    }
    KoCharacterStyle *charStyle = m_styleManager->characterStyle(index.internalId());

    // if the selected item correspond to a null characterStyle, send the null pointer. the tool should set the characterStyle as per paragraph
    Q_EMIT characterStyleSelected(charStyle);
    Q_EMIT doneWithFocus();
}

void SimpleCharacterWidget::slotShowStyleManager(int index)
{
    int styleId = m_sortedStylesModel->index(index, 0, QModelIndex()).internalId();
    Q_EMIT showStyleManager(styleId);
    Q_EMIT doneWithFocus();
}

void SimpleCharacterWidget::slotCharacterStyleApplied(const KoCharacterStyle *style)
{
    m_sortedStylesModel->styleApplied(style);
}
