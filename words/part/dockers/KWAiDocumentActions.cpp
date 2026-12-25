/* SPDX-License-Identifier: LGPL-2.0-or-later */

#include "KWAiAssistantDocker.h"

#include "KWDocument.h"
#include "KWPageManager.h"
#include "KWView.h"

#include <KActionCollection>
#include <KLocalizedString>
#include <KoListLevelProperties.h>
#include <KoListStyle.h>
#include <KoMainWindow.h>
#include <KoParagraphStyle.h>
#include <KoStyleManager.h>
#include <KoTextDocument.h>
#include <KoTextEditor.h>
#include <KoToolBase.h>
#include <KoToolManager.h>
#include <QAction>
#include <QColor>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextLayout>
#include <QTextTable>
#include <QUrl>
#include <kundo2command.h>
#include <kundo2stack.h>

#include <algorithm>

namespace
{
const QHash<QString, QString> textOperations{
    {QStringLiteral("uppercase"), QStringLiteral("uppercase")}, {QStringLiteral("lowercase"), QStringLiteral("lowercase")},
    {QStringLiteral("insert_text"), QStringLiteral("insert")}, {QStringLiteral("replace_text"), QStringLiteral("replace")},
    {QStringLiteral("delete_text"), QStringLiteral("delete")}, {QStringLiteral("remove_literal"), QStringLiteral("remove_literal")},
    {QStringLiteral("insert_link"), QStringLiteral("link")}};
const QStringList formattingOperations{
    QStringLiteral("bold"), QStringLiteral("unbold"), QStringLiteral("italic"), QStringLiteral("unitalic"),
    QStringLiteral("underline"), QStringLiteral("no_underline"), QStringLiteral("strikethrough"),
    QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right"), QStringLiteral("justify"),
    QStringLiteral("indent"), QStringLiteral("outdent"), QStringLiteral("font"), QStringLiteral("font_size"),
    QStringLiteral("color"), QStringLiteral("highlight"), QStringLiteral("bullets"), QStringLiteral("numbering"),
    QStringLiteral("paragraph_style"), QStringLiteral("line_spacing")};
const QStringList tableOperations{
    QStringLiteral("row_above"), QStringLiteral("row_below"), QStringLiteral("column_left"), QStringLiteral("column_right"),
    QStringLiteral("delete_row"), QStringLiteral("delete_column"), QStringLiteral("merge_cells"), QStringLiteral("split_cells")};
const QStringList editorOperations{QStringLiteral("find"),
                                   QStringLiteral("find_replace"),
                                   QStringLiteral("go_to_page"),
                                   QStringLiteral("go_to_heading"),
                                   QStringLiteral("start_document"),
                                   QStringLiteral("end_document"),
                                   QStringLiteral("select_all"),
                                   QStringLiteral("page_break"),
                                   QStringLiteral("line_break")};

enum class CommandContext {
    Document,
    EditableText,
    Table
};
enum class CheckState {
    Toggle,
    On,
    Off
};

struct EditorCommand {
    const char *name;
    const char *actionId;
    const char *phrases;
    CommandContext context = CommandContext::Document;
    CheckState checkState = CheckState::Toggle;
    bool confirm = false;
};

using enum CommandContext;
using enum CheckState;

// Each entry uses the same handler as the corresponding Words UI action.
// File paths, clipboard mutations and arbitrary action IDs are never model arguments.
const EditorCommand editorCommands[] = {
    {"undo", "edit_undo", "undo|undo last change|undo the last change"},
    {"redo", "edit_redo", "redo|redo last change|redo the last change"},
    {"save", "file_save", "save|save the document|save this document|save my document", Document, Toggle, true},
    {"save_as", "file_save_as", "save as|save a copy|open save as"},
    {"export_pdf", "file_export_pdf", "export as pdf|export to pdf|save as pdf|export pdf"},
    {"print_preview", "file_print_preview", "print preview|show print preview|open print preview"},
    {"document_properties", "file_documentinfo", "document properties|show document properties|open document properties"},
    {"find", "ribbon_edit_find", "open find|show find"},
    {"find_replace", "edit_replace", "find and replace|open find and replace|show find and replace"},
    {"previous_page", "page_previous", "previous page|go to previous page|go to the previous page"},
    {"next_page", "page_next", "next page|go to next page|go to the next page"},
    {"page_setup", "format_page", "page setup|open page setup|page layout settings|open page layout settings"},
    {"word_count_panel", "view_wordCount", "show word count|show word count panel|open word count panel", Document, On},
    {"show_ruler", "show_ruler", "show ruler|show the ruler|turn on the ruler", Document, On},
    {"hide_ruler", "show_ruler", "hide ruler|hide the ruler|turn off the ruler", Document, Off},
    {"show_grid", "view_grid", "show grid|show the grid|show gridlines", Document, On},
    {"hide_grid", "view_grid", "hide grid|hide the grid|hide gridlines", Document, Off},
    {"show_guides", "view_show_guides", "show guides|show the guides", Document, On},
    {"hide_guides", "view_show_guides", "hide guides|hide the guides", Document, Off},
    {"show_formatting_marks", "view_formattingchars", "show formatting marks|show paragraph marks|show nonprinting characters", Document, On},
    {"hide_formatting_marks", "view_formattingchars", "hide formatting marks|hide paragraph marks|hide nonprinting characters", Document, Off},
    {"show_table_borders", "view_tableborders", "show table boundaries|show table borders", Document, On},
    {"hide_table_borders", "view_tableborders", "hide table boundaries|hide table borders", Document, Off},
    {"show_status_bar", "showStatusBar", "show status bar|show the status bar", Document, On},
    {"hide_status_bar", "showStatusBar", "hide status bar|hide the status bar", Document, Off},
    {"enter_full_screen", "view_fullscreen", "enter full screen|go full screen", Document, On},
    {"exit_full_screen", "view_fullscreen", "exit full screen|leave full screen", Document, Off},
    {"create_header", "insert_header", "insert a header|add a header|create a header"},
    {"create_footer", "insert_footer", "insert a footer|add a footer|create a footer"},
    {"insert_page_number", "insert_page_number", "insert page number|insert a page number|add a page number", EditableText},
    {"insert_bookmark", "ribbon_insert_bookmark", "insert bookmark|insert a bookmark|add a bookmark", EditableText},
    {"insert_special_character", "insert_specialchar", "insert special character|insert a special character|open special characters", EditableText},
    {"insert_section", "insert_section", "insert a section|add a section", EditableText},
    {"insert_comment", "insert_annotation", "insert a comment|add a comment|insert an annotation", EditableText},
    {"nonbreaking_space", "nonbreaking_space", "insert a nonbreaking space|insert a non breaking space", EditableText},
    {"nonbreaking_hyphen", "nonbreaking_hyphen", "insert a nonbreaking hyphen|insert a non breaking hyphen", EditableText},
    {"soft_hyphen", "soft_hyphen", "insert a soft hyphen", EditableText},
    {"superscript", "format_super", "superscript|apply superscript|make selected text superscript", EditableText, On},
    {"subscript", "format_sub", "subscript|apply subscript|make selected text subscript", EditableText, On},
    {"increase_font_size", "fontsizeup", "increase font size|increase the font size|make the font bigger", EditableText},
    {"decrease_font_size", "fontsizedown", "decrease font size|decrease the font size|make the font smaller", EditableText},
    {"table_dialog", "insert_table", "open insert table dialog|open the insert table dialog", EditableText},
    {"table_properties", "format_table", "table properties|open table properties|open table settings", Table},
    {"select_table", "select_table", "select table|select the table|select the current table", Table},
    {"paragraph_dialog", "format_paragraph", "open paragraph settings|open paragraph dialog|paragraph settings", EditableText},
    {"font_dialog", "format_font", "open font settings|open font dialog|font settings", EditableText},
    {"manage_styles", "format_stylist", "manage styles|open style manager|open manage styles", EditableText},
};

QString commandPhrase(QString value)
{
    static const QRegularExpression prefix(QStringLiteral(R"(^(?:(?:please|now|could you|can you|would you)\s+)+)"));
    static const QRegularExpression separator(QStringLiteral(R"([^\p{L}\p{N}]+)"));
    return value.toCaseFolded().replace(separator, QStringLiteral(" ")).simplified().remove(prefix);
}

QStringList commandAliases(const EditorCommand &command)
{
    return QString::fromLatin1(command.phrases).split(QLatin1Char('|'));
}

const EditorCommand *registeredCommand(const QString &name)
{
    const auto match = std::find_if(std::begin(editorCommands), std::end(editorCommands), [&name](const EditorCommand &command) {
        return name == QLatin1String(command.name);
    });
    return match == std::end(editorCommands) ? nullptr : match;
}

class InsertDocumentDraftCommand : public KUndo2Command
{
public:
    InsertDocumentDraftCommand(QTextDocument *document, int position, const QStringList &paragraphs, bool append)
        : KUndo2Command(kundo2_i18n("Insert Draft"))
        , m_document(document)
        , m_position(position)
        , m_paragraphs(paragraphs)
        , m_append(append)
    {
    }

    void redo() override
    {
        if (!m_firstRun) {
            KUndo2Command::redo();
            return;
        }
        m_firstRun = false;
        if (!m_document) {
            return;
        }

        QTextCursor cursor(m_document);
        cursor.setPosition(m_position);
        cursor.beginEditBlock();
        if (!m_append) {
            const bool beforeParagraph = cursor.atBlockStart();
            const QTextBlockFormat originalBlock = cursor.blockFormat();
            const QTextCharFormat originalBlockText = cursor.blockCharFormat();
            cursor.insertBlock(originalBlock, originalBlockText);
            cursor.setPosition(m_position);
            if (beforeParagraph) {
                cursor.setBlockFormat(QTextBlockFormat());
                cursor.setBlockCharFormat(QTextCharFormat());
            }
        }

        QTextCharFormat plainText;
        plainText.setFontWeight(QFont::Normal);
        bool newParagraph = m_append || !cursor.atBlockStart();
        for (const QString &paragraph : m_paragraphs) {
            if (newParagraph) {
                cursor.insertBlock(QTextBlockFormat(), plainText);
            }
            cursor.insertText(paragraph, plainText);
            newParagraph = true;
        }
        cursor.endEditBlock();
    }

private:
    const QPointer<QTextDocument> m_document;
    const int m_position;
    const QStringList m_paragraphs;
    const bool m_append;
    bool m_firstRun = true;
};

struct TextRange {
    int start;
    int end;
};

int requestedParagraphNumber(const QString &prompt)
{
    static const QRegularExpression ordinalBefore(
        QStringLiteral(R"(\b(\d+(?:st|nd|rd|th)?|first|second|third|fourth|fifth|sixth|seventh|eighth|ninth|tenth)\s+paragraph\b)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression numberAfter(QStringLiteral(R"(\bparagraph\s+(?:number\s+)?#?\s*(\d+)\b)"),
                                                QRegularExpression::CaseInsensitiveOption);
    auto leading = ordinalBefore.globalMatch(prompt);
    auto trailing = numberAfter.globalMatch(prompt);
    const auto match = leading.hasNext() ? leading.next() : trailing.hasNext() ? trailing.next() : QRegularExpressionMatch();
    if (!match.hasMatch() || leading.hasNext() || trailing.hasNext()) {
        return 0;
    }
    const QString ordinal = match.captured(1).toLower();
    static const QStringList words{QStringLiteral("first"), QStringLiteral("second"), QStringLiteral("third"), QStringLiteral("fourth"),
                                   QStringLiteral("fifth"), QStringLiteral("sixth"), QStringLiteral("seventh"),
                                   QStringLiteral("eighth"), QStringLiteral("ninth"), QStringLiteral("tenth")};
    const qsizetype index = words.indexOf(ordinal);
    if (index >= 0) {
        return int(index) + 1;
    }
    static const QRegularExpression ordinalSuffix(QStringLiteral("(?:st|nd|rd|th)$"));
    QString number = ordinal;
    return number.remove(ordinalSuffix).toInt();
}

int requestedFirstParagraphCount(const QString &prompt)
{
    static const QRegularExpression countPattern(
        QStringLiteral(R"(\bfirst\s+(\d+|one|two|three|four|five|six|seven|eight|nine|ten)\s+paragraphs?\b)"),
        QRegularExpression::CaseInsensitiveOption);
    auto matches = countPattern.globalMatch(prompt);
    if (!matches.hasNext()) {
        return 0;
    }
    const auto match = matches.next();
    if (matches.hasNext() || requestedParagraphNumber(prompt) > 0) {
        return 0;
    }
    const QString count = match.captured(1).toLower();
    static const QStringList names{QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three"),
                                   QStringLiteral("four"), QStringLiteral("five"), QStringLiteral("six"),
                                   QStringLiteral("seven"), QStringLiteral("eight"), QStringLiteral("nine"),
                                   QStringLiteral("ten")};
    const qsizetype index = names.indexOf(count);
    return index >= 0 ? int(index) + 1 : count.toInt();
}

TextRange firstLineRange(QTextDocument *document)
{
    const QTextBlock first = document->rootFrame()->begin().currentBlock();
    if (!first.isValid() || first.blockFormat().boolProperty(KoParagraphStyle::HiddenByTable)) {
        return {-1, -1};
    }
    const int start = first.position();
    const int paragraphEnd = start + first.length() - 1;
    if (start == paragraphEnd) {
        return {start, start};
    }
    const QTextLayout *layout = first.layout();
    const QTextLine line = layout && layout->lineCount() > 0 ? layout->lineAt(0) : QTextLine();
    if (!line.isValid() || line.textStart() != 0 || line.textLength() <= 0) {
        return {-1, -1};
    }
    return {start, qMin(paragraphEnd, start + line.textLength())};
}

TextRange targetRange(KoTextEditor *editor, const QString &target, int picturePosition, int paragraphNumber = 0)
{
    if (target == QStringLiteral("selection")) {
        return {qMin(editor->position(), editor->anchor()), qMax(editor->position(), editor->anchor())};
    }
    if (target == QStringLiteral("cursor")) {
        return {editor->position(), editor->position()};
    }
    if ((target == QStringLiteral("before_picture") || target == QStringLiteral("after_picture")) && picturePosition >= 0) {
        const int position = picturePosition + (target == QStringLiteral("after_picture") ? 1 : 0);
        return {position, position};
    }
    QTextDocument *document = editor->document();
    if (target == QStringLiteral("first_line")) {
        return firstLineRange(document);
    }
    if (target == QStringLiteral("document")) {
        return {0, document->characterCount() - 1};
    }
    QTextFrame *root = document->rootFrame();
    QTextBlock block;
    const bool lastParagraph = target == QStringLiteral("last_paragraph");
    if (paragraphNumber > 0 || lastParagraph) {
        int index = 0;
        for (auto it = root->begin(); !it.atEnd(); ++it) {
            const QTextBlock candidate = it.currentBlock();
            if (!candidate.isValid() || candidate.blockFormat().boolProperty(KoParagraphStyle::HiddenByTable)
                || candidate.text().trimmed().isEmpty()) {
                continue;
            }
            if (lastParagraph) {
                block = candidate;
            } else if (++index == paragraphNumber) {
                block = candidate;
                break;
            }
        }
    } else if (target == QStringLiteral("first_paragraph")) {
        block = root->begin().currentBlock();
    }
    return block.isValid() ? TextRange{block.position(), block.position() + block.length() - 1} : TextRange{-1, -1};
}

int removeLiteral(KoTextEditor *editor, TextRange range, const QString &literal)
{
    if (literal.isEmpty() || literal.contains(QChar::ObjectReplacementCharacter)
        || literal.contains(QChar::ParagraphSeparator) || literal.contains(QChar::LineSeparator)
        || literal.contains(QLatin1Char('\n')) || literal.contains(QLatin1Char('\r'))) {
        return 0;
    }
    QTextCursor cursor(editor->document());
    cursor.setPosition(range.start);
    cursor.setPosition(range.end, QTextCursor::KeepAnchor);
    const QString text = cursor.selectedText();
    QList<int> matches;
    for (qsizetype offset = text.indexOf(literal); offset >= 0; offset = text.indexOf(literal, offset + literal.size())) {
        matches.append(range.start + int(offset));
    }
    if (matches.isEmpty()) {
        return 0;
    }

    editor->beginEditBlock(kundo2_i18n("Remove Literal Text"));
    cursor.beginEditBlock();
    for (auto it = matches.crbegin(); it != matches.crend(); ++it) {
        cursor.setPosition(*it);
        cursor.setPosition(*it + int(literal.size()), QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    }
    cursor.endEditBlock();
    editor->endEditBlock();
    return int(matches.size());
}

bool changeCase(KoTextEditor *editor, TextRange range, bool upper)
{
    struct Replacement {
        int start;
        int end;
        QString text;
        QTextCharFormat format;
    };
    QList<Replacement> changes;
    for (QTextBlock block = editor->document()->findBlock(range.start);
         block.isValid() && block.position() < range.end; block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            const int start = qMax(range.start, fragment.position());
            const int end = qMin(range.end, fragment.position() + fragment.length());
            if (start >= end) {
                continue;
            }
            const QString original = fragment.text().mid(start - fragment.position(), end - start);
            const QString replacement = upper ? original.toUpper() : original.toLower();
            if (replacement != original && !original.contains(QChar::ObjectReplacementCharacter)) {
                changes.append({start, end, replacement, fragment.charFormat()});
            }
        }
    }
    if (changes.isEmpty()) {
        return false;
    }

    editor->beginEditBlock(kundo2_i18n("Change Text Case"));
    QTextCursor cursor(editor->document());
    cursor.beginEditBlock();
    for (auto it = changes.crbegin(); it != changes.crend(); ++it) {
        cursor.setPosition(it->start);
        cursor.setPosition(it->end, QTextCursor::KeepAnchor);
        cursor.insertText(it->text, it->format);
    }
    cursor.endEditBlock();
    editor->endEditBlock();
    return true;
}

bool applyFormatting(KoTextEditor *editor, const QString &operation, const QString &text)
{
    static const QHash<QString, Qt::Alignment> alignments{
        {QStringLiteral("left"), Qt::AlignLeft}, {QStringLiteral("center"), Qt::AlignHCenter},
        {QStringLiteral("right"), Qt::AlignRight}, {QStringLiteral("justify"), Qt::AlignJustify}};
    if (alignments.contains(operation)) {
        editor->setHorizontalTextAlignment(alignments.value(operation));
    } else if (operation == QStringLiteral("bold") || operation == QStringLiteral("unbold")) {
        editor->bold(operation == QStringLiteral("bold"));
    } else if (operation == QStringLiteral("italic") || operation == QStringLiteral("unitalic")) {
        editor->italic(operation == QStringLiteral("italic"));
    } else if (operation == QStringLiteral("underline") || operation == QStringLiteral("no_underline")) {
        editor->underline(operation == QStringLiteral("underline"));
    } else if (operation == QStringLiteral("strikethrough")) {
        editor->strikeOut(true);
    } else if (operation == QStringLiteral("indent")) {
        editor->increaseIndent();
    } else if (operation == QStringLiteral("outdent")) {
        editor->decreaseIndent();
    } else if (operation == QStringLiteral("font") && !text.isEmpty()) {
        editor->setFontFamily(text);
    } else if (operation == QStringLiteral("font_size")) {
        bool ok = false;
        const qreal size = text.toDouble(&ok);
        if (!ok || size < 1 || size > 200) {
            return false;
        }
        editor->setFontSize(size);
    } else if (operation == QStringLiteral("color") || operation == QStringLiteral("highlight")) {
        const QColor color = QColor::fromString(text);
        if (!color.isValid()) {
            return false;
        }
        if (operation == QStringLiteral("color")) {
            editor->setTextColor(color);
        } else {
            editor->setTextBackgroundColor(color);
        }
    } else if (operation == QStringLiteral("bullets") || operation == QStringLiteral("numbering")) {
        KoListLevelProperties properties;
        properties.setLevel(1);
        if (operation == QStringLiteral("bullets")) {
            properties.setLabelType(KoListStyle::BulletCharLabelType);
            properties.setBulletCharacter(QChar(0x2022));
        } else {
            properties.setLabelType(KoListStyle::NumberLabelType);
            properties.setNumberFormat(KoOdfNumberDefinition::Numeric);
            properties.setListItemSuffix(QStringLiteral("."));
        }
        editor->setListProperties(properties);
    } else if (operation == QStringLiteral("paragraph_style")) {
        auto *manager = KoTextDocument(editor->document()).styleManager();
        auto *style = manager ? manager->paragraphStyle(text) : nullptr;
        if (!style) {
            return false;
        }
        editor->setStyle(style);
    } else if (operation == QStringLiteral("line_spacing")) {
        bool ok = false;
        const qreal multiple = text.toDouble(&ok);
        if (!ok || multiple < 0.5 || multiple > 5) {
            return false;
        }
        QTextBlockFormat format;
        format.setProperty(KoParagraphStyle::PercentLineHeight, multiple * 100);
        format.setProperty(KoParagraphStyle::FixedLineHeight, 0);
        format.setProperty(KoParagraphStyle::LineSpacing, 0);
        editor->applyDirectFormatting(QTextCharFormat(), format, KoListLevelProperties());
    } else {
        return false;
    }
    return true;
}
}

QAction *KWAiAssistantDocker::editorAction(const QString &id) const
{
    if (!m_view || m_view->mainWindow()->rootView() != m_view) {
        return nullptr;
    }
    if (auto *action = m_view->actionCollection()->action(id)) {
        return action;
    }
    if (auto *action = m_view->mainWindow()->actionCollection()->action(id)) {
        return action;
    }
    auto *tool = KoToolManager::instance()->toolById(m_canvas, QStringLiteral("TextToolFactory_ID"));
    return tool ? tool->action(id) : nullptr;
}

bool KWAiAssistantDocker::runRegisteredCommand(const QString &prompt)
{
    const QString phrase = commandPhrase(prompt);
    if (phrase == QStringLiteral("list words commands") || phrase == QStringLiteral("list words actions") || phrase == QStringLiteral("list supported commands")
        || phrase == QStringLiteral("what can you do")) {
        showCommandInventory();
        return true;
    }
    for (const auto &command : editorCommands) {
        if (!commandAliases(command).contains(phrase)) {
            continue;
        }
        m_response->clear();
        m_apply->setEnabled(false);
        m_status->clear();
        runEditorCommand(QString::fromLatin1(command.name), {});
        return true;
    }
    return false;
}

void KWAiAssistantDocker::showCommandInventory()
{
    QStringList connected;
    QSet<QString> connectedIds;
    for (const auto &command : editorCommands) {
        const QString id = QString::fromLatin1(command.actionId);
        connectedIds.insert(id);
        if (auto *action = editorAction(id)) {
            const QString phrase = commandAliases(command).first();
            connected.append(action->isEnabled() ? phrase : i18n("%1 (unavailable here)", phrase));
        }
    }
    QStringList textCommands = textOperations.keys() + formattingOperations + editorOperations + tableOperations;
    textCommands.append({QStringLiteral("insert_table"),
                         QStringLiteral("move_table_to_start"),
                         QStringLiteral("delete_numbered_paragraph"),
                         QStringLiteral("delete_first_paragraphs"),
                         QStringLiteral("insert_image"),
                         QStringLiteral("rephrase_selection")});
    for (QString &name : textCommands) {
        name.replace(QLatin1Char('_'), QLatin1Char(' '));
    }
    textCommands.removeDuplicates();
    textCommands.sort();
    connected.sort();

    QMap<QString, QString> other;
    if (m_view && m_view->mainWindow()->rootView() == m_view) {
        const auto collect = [&other, &connectedIds](QAction *action, const QString &id) {
            if (!id.isEmpty() && !connectedIds.contains(id) && !action->text().isEmpty() && !action->isSeparator()) {
                QString label = action->text();
                label.remove(QLatin1Char('&'));
                other.insert(id, i18n("%1 [%2]", label, id));
            }
        };
        for (auto *collection : {m_view->actionCollection(), m_view->mainWindow()->actionCollection()}) {
            for (auto *action : collection->actions()) {
                collect(action, action->objectName());
            }
        }
        if (auto *tool = KoToolManager::instance()->toolById(m_canvas, QStringLiteral("TextToolFactory_ID"))) {
            const auto actions = tool->actions();
            for (auto it = actions.cbegin(); it != actions.cend(); ++it) {
                collect(it.value(), it.key());
            }
        }
    }

    m_status->clear();
    m_apply->setEnabled(false);
    m_response->setPlainText(i18n("Direct Words commands\n%1\n\nText and document actions\n%2\n\nOther Words action IDs for this view\n%3",
                                  connected.join(QLatin1Char('\n')),
                                  textCommands.join(QLatin1Char('\n')),
                                  other.values().join(QLatin1Char('\n'))));
}

bool KWAiAssistantDocker::confirmDocumentChange(const QString &message)
{
    if (!m_view || m_view->mainWindow()->rootView() != m_view) {
        m_status->setText(i18n("Open the target document first."));
        return false;
    }
    const QPointer<KoTextEditor> editor = bodyEditor();
    const int revision = editor ? editor->document()->revision() : -1;
    const QPointer<KoTextEditor> cursorEditor = activeEditor();
    const int position = cursorEditor ? cursorEditor->position() : -1;
    const int anchor = cursorEditor ? cursorEditor->anchor() : -1;
    if (QMessageBox::question(this, i18n("Confirm AI action"), message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        m_status->setText(i18n("Action cancelled."));
        return false;
    }
    if (!m_view || m_view->mainWindow()->rootView() != m_view
        || (revision >= 0 && (!editor || editor != bodyEditor() || editor->document()->revision() != revision))
        || (position >= 0 && (!cursorEditor || cursorEditor != activeEditor() || cursorEditor->position() != position || cursorEditor->anchor() != anchor))) {
        m_status->setText(i18n("The document changed. Send the command again."));
        return false;
    }
    return true;
}

QJsonArray KWAiAssistantDocker::documentActionNames(KoTextEditor *editor, const QString &prompt) const
{
    QJsonArray names;
    QStringList textNames = textOperations.keys();
    textNames.sort();
    for (const QString &name : textNames + formattingOperations + editorOperations) {
        names.append(name);
    }
    names.append(QStringLiteral("insert_table"));
    names.append(QStringLiteral("move_table_to_start"));
    names.append(QStringLiteral("delete_numbered_paragraph"));
    names.append(QStringLiteral("delete_first_paragraphs"));
    if (editor && editor->currentTable()) {
        for (const QString &name : tableOperations) {
            names.append(name);
        }
    }
    const QString phrase = QLatin1Char(' ') + commandPhrase(prompt) + QLatin1Char(' ');
    for (const auto &command : editorCommands) {
        const QString name = QString::fromLatin1(command.name);
        auto *action = editorAction(QString::fromLatin1(command.actionId));
        if (names.contains(name) || !action || !action->isEnabled() || command.confirm
            || (command.context != Document && (!editor || !canEditDocument() || editor->isEditProtected()))
            || (command.context == Table && !editor->currentTable())) {
            continue;
        }
        const auto aliases = commandAliases(command);
        if (std::any_of(aliases.cbegin(), aliases.cend(), [&phrase](const QString &alias) {
                return phrase.contains(QLatin1Char(' ') + alias + QLatin1Char(' '));
            })) {
            names.append(name);
        }
    }
    return names;
}

void KWAiAssistantDocker::previewRewrite(const QUrl &endpoint, const QString &prompt, const QString &target)
{
    const QString instruction = QStringLiteral("Edit the selected text according to this instruction: %1\n"
                                               "Preserve facts and return only the text for the preview.").arg(prompt);
    if (target == QStringLiteral("selection") || target.isEmpty()) {
        request(endpoint, instruction, true);
        return;
    }
    KoTextEditor *editor = bodyEditor();
    if (!editor || (target != QStringLiteral("first_paragraph") && target != QStringLiteral("last_paragraph"))) {
        m_status->setText(i18n("Select text or specify the first or last paragraph to rewrite."));
        return;
    }
    const TextRange range = targetRange(editor, target, -1);
    if (range.start < 0 || range.start == range.end) {
        m_status->setText(i18n("That paragraph contains no text to rewrite."));
        return;
    }
    editor->setPosition(range.start);
    editor->setPosition(range.end, QTextCursor::KeepAnchor);
    if (editor->anchor() != range.start || editor->position() != range.end
        || editor->selectedText().contains(QChar::ObjectReplacementCharacter)) {
        m_status->setText(i18n("Choose a text-only paragraph to rewrite."));
        return;
    }
    request(endpoint, instruction, true, editor);
}

bool KWAiAssistantDocker::insertNewlineAfterNumberedParagraph(const QString &prompt)
{
    static const QRegularExpression command(
        QStringLiteral(R"(^(?:(?:please|now)\s+)*(?:insert|add)\s+(?:(?:a|one)\s+)?(?:new\s*line|blank\s+line|paragraph\s+break|new\s+paragraph)\s+after\s+(?:the\s+)?(\w+\s+paragraph|paragraph\s+(?:number\s+)?#?\s*\d+)[.!]?$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto requested = command.match(prompt);
    if (!requested.hasMatch()) {
        return false;
    }

    m_response->clear();
    m_apply->setEnabled(false);
    const QString target = requested.captured(1).simplified();
    const bool lastParagraph = target.compare(QStringLiteral("last paragraph"), Qt::CaseInsensitive) == 0;
    const int paragraph = requestedParagraphNumber(target);
    if (paragraph < 1 && !lastParagraph) {
        m_status->setText(i18n("Use a positive paragraph number."));
        return true;
    }
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return true;
    }
    const TextRange range = targetRange(editor, lastParagraph ? QStringLiteral("last_paragraph") : QString(), -1, paragraph);
    if (range.end < 0) {
        m_status->setText(lastParagraph ? i18n("There is no text paragraph in the document body.")
                                        : i18n("Paragraph %1 does not exist in the document body.", paragraph));
        return true;
    }

    const int anchor = editor->anchor();
    const int position = editor->position();
    editor->setPosition(range.end);
    if (editor->position() != range.end || editor->isEditProtected()) {
        editor->setPosition(anchor);
        editor->setPosition(position, QTextCursor::KeepAnchor);
        m_status->setText(i18n("The insertion point is protected."));
        return true;
    }
    editor->newLine();
    m_status->setText(lastParagraph ? i18n("Inserted a blank line after the last paragraph. Use Undo to revert it.")
                                    : i18n("Inserted a blank line after paragraph %1. Use Undo to revert it.", paragraph));
    return true;
}

bool KWAiAssistantDocker::formatNumberedParagraph(const QString &prompt)
{
    static const QRegularExpression setStyle(
        QStringLiteral(R"(^(?:(?:please|now)\s+)*(?:make|set|format)\s+(?:the\s+)?(.+?)\s+(?:as\s+)?(italic|italics|bold|underlined|not italic|not bold)[.!]?$)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression applyStyle(
        QStringLiteral(R"(^(?:(?:please|now)\s+)*(italicize|bold|underline|unbold|unitalicize)\s+(?:the\s+)?(.+?)[.!]?$)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression paragraphTarget(
        QStringLiteral(R"(^(?:\w+\s+paragraph|paragraph\s+(?:number\s+)?#?\s*\d+)$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto set = setStyle.match(prompt);
    const auto apply = applyStyle.match(prompt);
    if (!set.hasMatch() && !apply.hasMatch()) {
        return false;
    }

    const QString target = set.hasMatch() ? set.captured(1) : apply.captured(2);
    if (!paragraphTarget.match(target).hasMatch()) {
        return false;
    }
    const int paragraph = requestedParagraphNumber(target);
    if (paragraph < 1) {
        static const QRegularExpression digits(QStringLiteral("[0-9]"));
        if (!digits.match(target).hasMatch()) {
            return false;
        }
        m_response->clear();
        m_apply->setEnabled(false);
        m_status->setText(i18n("Use a positive paragraph number."));
        return true;
    }
    static const QHash<QString, QString> styles{
        {QStringLiteral("italicize"), QStringLiteral("italic")},
        {QStringLiteral("italics"), QStringLiteral("italic")},
        {QStringLiteral("underlined"), QStringLiteral("underline")},
        {QStringLiteral("not italic"), QStringLiteral("unitalic")},
        {QStringLiteral("not bold"), QStringLiteral("unbold")},
        {QStringLiteral("unitalicize"), QStringLiteral("unitalic")}};
    const QString style = (set.hasMatch() ? set.captured(2) : apply.captured(1)).toLower();
    m_response->clear();
    m_apply->setEnabled(false);
    runTextAction(QStringLiteral("format_text"), styles.value(style, style), {}, {}, -1, paragraph);
    return true;
}

bool KWAiAssistantDocker::runDocumentAction(const QJsonObject &decision, const QString &prompt, int picturePosition)
{
    const QString action = decision.value(QStringLiteral("action")).toString();
    const QString operation = textOperations.value(action, action);
    QString target = decision.value(QStringLiteral("target")).toString();
    QString text = decision.value(QStringLiteral("text")).toString();
    if (action == QStringLiteral("delete_numbered_paragraph") || action == QStringLiteral("delete_first_paragraphs")) {
        const bool startsAtFirst = action == QStringLiteral("delete_first_paragraphs");
        const int requestedNumber = startsAtFirst ? requestedFirstParagraphCount(prompt) : requestedParagraphNumber(prompt);
        static const QRegularExpression responseNumber(QStringLiteral(R"(^\s*(\d+)\.?\s*$)"));
        bool ok = false;
        const int modelNumber = responseNumber.match(text).captured(1).toInt(&ok);
        if (!ok || requestedNumber < 1 || requestedNumber != modelNumber) {
            m_status->setText(startsAtFirst ? i18n("Specify how many opening paragraphs to delete, such as “delete the first two paragraphs.”")
                                            : i18n("Specify one paragraph number to delete, such as “delete paragraph 2.”"));
            return true;
        }
        removeNumberedParagraphs(startsAtFirst ? 1 : requestedNumber, requestedNumber);
        return true;
    }
    const bool format = formattingOperations.contains(action);
    const int paragraphNumber = format ? requestedParagraphNumber(prompt) : 0;
    static const QRegularExpression tableScope(
        QStringLiteral(R"(\b(?:in|inside|within|of)\s+(?:(?:the|this|a)\s+)?(?:table|cell)\b)"),
        QRegularExpression::CaseInsensitiveOption);
    if (paragraphNumber > 0 && tableScope.match(prompt).hasMatch()) {
        m_status->setText(i18n("Select the text inside the table to format it."));
        return true;
    }
    if (textOperations.contains(action) || format) {
        if (target.isEmpty()) {
            KoTextEditor *editor = activeEditor();
            target = editor && editor->hasSelection() ? QStringLiteral("selection") : QStringLiteral("cursor");
        }
        static const QRegularExpression quote(QStringLiteral(R"quote("([^"]+)"|“([^”]+)”|'([^']+)')quote"));
        if (operation == QStringLiteral("insert") || operation == QStringLiteral("replace") || operation == QStringLiteral("remove_literal")) {
            auto matches = quote.globalMatch(prompt);
            if (matches.hasNext()) {
                const auto match = matches.next();
                if (!matches.hasNext()) {
                    text = match.captured(match.hasCaptured(1) ? 1 : match.hasCaptured(2) ? 2 : 3);
                }
            }
            if (text.isEmpty() || !prompt.contains(text)) {
                m_status->setText(i18n("Specify the exact text in quotation marks."));
                return true;
            }
        }
        static const QRegularExpression literalRequest(QStringLiteral(R"(\b(?:characters?|asterisks?|symbols?|occurrences?|word)\b)"),
                                                       QRegularExpression::CaseInsensitiveOption);
        if (operation == QStringLiteral("delete") && (quote.match(prompt).hasMatch() || literalRequest.match(prompt).hasMatch())) {
            m_status->setText(i18n("Specify the exact text to remove in quotation marks and name its target."));
            return true;
        }
        if (operation == QStringLiteral("remove_literal")) {
            static const QHash<QString, QRegularExpression> literalTargets{
                {QStringLiteral("first_line"), QRegularExpression(QStringLiteral(R"(\b(?:first|1st|opening|top)\s+(?:(?:displayed|visible)\s+)?line\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("first_paragraph"), QRegularExpression(QStringLiteral(R"(\b(?:first|1st|opening)\s+paragraph\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("last_paragraph"), QRegularExpression(QStringLiteral(R"(\b(?:last|final)\s+paragraph\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("selection"), QRegularExpression(QStringLiteral(R"(\b(?:selection|selected|highlighted|marked)\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("document"), QRegularExpression(QStringLiteral(R"(\b(?:whole|entire|throughout\s+the)\s+document\b)"), QRegularExpression::CaseInsensitiveOption)}};
            if (!literalTargets.contains(target) || !literalTargets.value(target).match(prompt).hasMatch()) {
                m_status->setText(i18n("Specify where to remove the matching text, such as the first line or the selection."));
                return true;
            }
        }
        if (operation == QStringLiteral("delete") || operation == QStringLiteral("replace")) {
            static const QHash<QString, QRegularExpression> targets{
                {QStringLiteral("first_line"), QRegularExpression(QStringLiteral(R"(\b(?:first|opening|top)\s+(?:(?:displayed|visible)\s+)?line\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("first_paragraph"), QRegularExpression(QStringLiteral(R"(\b(?:first|opening)\s+paragraph\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("last_paragraph"), QRegularExpression(QStringLiteral(R"(\b(?:(?:last|final)\s+paragraph|paragraph\b.*\b(?:end|bottom))\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("selected_paragraphs"), QRegularExpression(QStringLiteral(R"(\b(?:selected|selection|highlighted|marked|this|these)\b)"), QRegularExpression::CaseInsensitiveOption)},
                {QStringLiteral("selection"), QRegularExpression(QStringLiteral(R"(\b(?:selected|selection|highlighted|marked|this|these)\b)"), QRegularExpression::CaseInsensitiveOption)}};
            if (!targets.contains(target) || !targets.value(target).match(prompt).hasMatch()) {
                m_status->setText(i18n("Specify the first line, first or last paragraph, or selected text as the target."));
                return true;
            }
            if (operation == QStringLiteral("delete")) {
                if (target == QStringLiteral("first_line")) {
                    removeFirstLine();
                    return true;
                }
                if (target == QStringLiteral("last_paragraph")) {
                    removeLastParagraph();
                    return true;
                }
                if (target == QStringLiteral("selected_paragraphs")) {
                    removeSelectedParagraphs();
                    return true;
                }
            }
        }
        if (operation == QStringLiteral("insert") && target == QStringLiteral("after_picture")) {
            insertTextAfterPicture(picturePosition, text);
            return true;
        }
        if (!runTextAction(format ? QStringLiteral("format_text") : QStringLiteral("edit_text"), operation, target, text, picturePosition, paragraphNumber)
            && m_status->text().isEmpty()) {
            m_status->setText(i18n("That edit needs a supported target and value."));
        }
        return true;
    }
    if (action == QStringLiteral("move_table_to_start")) {
        moveTableToStart();
        return true;
    }
    if (action == QStringLiteral("insert_table") || tableOperations.contains(action)) {
        if (action == QStringLiteral("insert_table")) {
            static const QRegularExpression dimensions(
                QStringLiteral(R"(\b(\d{1,2})\s*(?:[x×]\s*|rows?\s*(?:and\s*)?)(\d{1,2})(?:\s*columns?)?\b)"),
                QRegularExpression::CaseInsensitiveOption);
            const auto match = dimensions.match(prompt);
            text = match.hasMatch() ? match.captured(1) + QLatin1Char('x') + match.captured(2) : QString();
        }
        if (!runTableAction(action == QStringLiteral("insert_table") ? QStringLiteral("insert") : operation, text)) {
            m_status->setText(i18n("Place the cursor in a table for this command, or specify the new table dimensions."));
        }
        return true;
    }
    if (editorOperations.contains(action) || registeredCommand(action)) {
        if (!runEditorCommand(operation, text)) {
            m_status->setText(i18n("That Words command is unavailable in the current document."));
        }
        return true;
    }
    return false;
}

bool KWAiAssistantDocker::runTextAction(const QString &action, const QString &operation, const QString &target, const QString &text, int picturePosition, int paragraphNumber)
{
    if (!canEditDocument()) {
        m_status->setText(i18n("Open an editable document first."));
        return false;
    }
    const bool currentTarget = paragraphNumber == 0 && (target == QStringLiteral("selection") || target == QStringLiteral("cursor"));
    KoTextEditor *editor = currentTarget ? activeEditor() : bodyEditor();
    if (!editor) {
        return false;
    }
    if ((target == QStringLiteral("before_picture") || target == QStringLiteral("after_picture"))
        && inlinePicturePosition(editor->document()) != picturePosition) {
        return false;
    }
    TextRange range = targetRange(editor, paragraphNumber > 0 ? QString() : target, picturePosition, paragraphNumber);
    if (range.start < 0 || (target == QStringLiteral("selection") && range.start == range.end)) {
        m_status->setText(paragraphNumber > 0 ? i18n("Paragraph %1 does not exist in the document body.", paragraphNumber)
                                              : i18n("Select text or specify an available target in the document."));
        return false;
    }
    if (action == QStringLiteral("edit_text") && operation == QStringLiteral("insert")) {
        range.start = range.end;
    }
    if (action == QStringLiteral("edit_text") && operation == QStringLiteral("delete")) {
        QTextDocument *document = editor->document();
        if (target == QStringLiteral("first_paragraph") || target == QStringLiteral("last_paragraph")) {
            const QTextBlock block = document->findBlock(range.start);
            const QTextBlock previous = block.previous();
            const QTextBlock next = block.next();
            if (previous.isValid() && QTextCursor(previous).currentFrame() == document->rootFrame()) {
                --range.start;
            } else if (next.isValid() && QTextCursor(next).currentFrame() == document->rootFrame()) {
                range.end = next.position();
            }
        }
        if (removeText(editor, range.start, range.end)) {
            m_status->setText(i18n("Deleted the requested text. Use Undo to restore it."));
            return true;
        }
        return false;
    }

    const int oldAnchor = editor->anchor();
    const int oldPosition = editor->position();
    editor->setPosition(range.start);
    editor->setPosition(range.end, QTextCursor::KeepAnchor);
    const auto restore = [editor, oldAnchor, oldPosition] {
        editor->setPosition(oldAnchor);
        editor->setPosition(oldPosition, QTextCursor::KeepAnchor);
    };
    if (editor->anchor() != range.start || editor->position() != range.end || editor->isEditProtected()) {
        restore();
        m_status->setText(i18n("The target text could not be edited."));
        return false;
    }

    if (action == QStringLiteral("format_text")) {
        if (!applyFormatting(editor, operation, text)) {
            restore();
            return false;
        }
    } else if (operation == QStringLiteral("uppercase") || operation == QStringLiteral("lowercase")) {
        if (range.start == range.end) {
            restore();
            m_status->setText(i18n("Select text or specify a paragraph to change its case."));
            return false;
        }
        if (!changeCase(editor, range, operation == QStringLiteral("uppercase"))) {
            restore();
            m_status->setText(i18n("The target already has the requested case."));
            return true;
        }
    } else if (operation == QStringLiteral("remove_literal")) {
        if (target == QStringLiteral("document") && !confirmDocumentChange(i18n("Remove all matching text throughout the document?"))) {
            return true;
        }
        const int count = removeLiteral(editor, range, text);
        if (count == 0) {
            restore();
            m_status->setText(i18n("The specified text was not found in the target."));
        } else {
            m_status->setText(i18np("Removed one match. Use Undo to restore it.", "Removed %1 matches. Use Undo to restore them.", count));
        }
        return true;
    } else if (operation == QStringLiteral("insert") || (operation == QStringLiteral("replace") && range.start != range.end)) {
        editor->insertText(text);
    } else if (operation == QStringLiteral("link")) {
        const QUrl url(text);
        if (!url.isValid() || (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http")
                               && url.scheme() != QStringLiteral("mailto"))) {
            restore();
            return false;
        }
        editor->insertText(editor->hasSelection() ? editor->selectedText() : text, text);
    } else {
        restore();
        return false;
    }
    m_status->setText(paragraphNumber > 0 ? i18n("Formatted paragraph %1. Use Undo to revert it.", paragraphNumber)
                                          : i18n("Applied the requested edit. Use Undo to revert it."));
    return true;
}

void KWAiAssistantDocker::removeFirstLine(int count)
{
    if (count < 1) {
        m_status->setText(i18n("Use a positive line count."));
        return;
    }
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return;
    }

    QTextDocument *document = editor->document();
    int remaining = count;
    TextRange range{-1, -1};
    for (auto it = document->rootFrame()->begin(); !it.atEnd(); ++it) {
        const QTextBlock block = it.currentBlock();
        if (!block.isValid() || block.blockFormat().boolProperty(KoParagraphStyle::HiddenByTable)) {
            break;
        }
        const QTextLayout *layout = block.layout();
        const bool empty = block.length() == 1;
        const int lines = empty ? 1 : layout ? layout->lineCount() : 0;
        if (lines == 0) {
            break;
        }
        if (range.start < 0) {
            range.start = block.position();
        }
        if (remaining <= lines) {
            const int blockEnd = block.position() + block.length() - 1;
            if (remaining == lines) {
                range.end = blockEnd;
                const QTextBlock next = block.next();
                if (next.isValid() && QTextCursor(next).currentFrame() == document->rootFrame()) {
                    range.end = next.position();
                }
            } else {
                const QTextLine line = layout->lineAt(remaining - 1);
                range.end = qMin(blockEnd, block.position() + line.textStart() + line.textLength());
            }
            break;
        }
        remaining -= lines;
    }
    if (range.end < 0) {
        m_status->setText(i18np("The first body line is unavailable.", "Could not locate %1 opening body lines before a table or the end of the laid-out text.", count));
        return;
    }
    if (removeText(editor, range.start, range.end)) {
        m_status->setText(i18np("Removed the first line. Use Undo to restore it.", "Removed the first %1 lines. Use Undo to restore them.", count));
    }
}

void KWAiAssistantDocker::removeNumberedParagraphs(int firstNumber, int lastNumber)
{
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return;
    }

    QTextFrame *root = editor->document()->rootFrame();
    QTextBlock first;
    QTextBlock last;
    int number = 0;
    for (auto it = root->begin(); !it.atEnd(); ++it) {
        const QTextBlock paragraph = it.currentBlock();
        if (first.isValid() && (it.currentFrame() || (paragraph.isValid() && paragraph.blockFormat().boolProperty(KoParagraphStyle::HiddenByTable)))) {
            m_status->setText(i18n("The requested paragraphs span a table or another embedded frame."));
            return;
        }
        if (!paragraph.isValid() || paragraph.blockFormat().boolProperty(KoParagraphStyle::HiddenByTable)
            || paragraph.text().trimmed().isEmpty()) {
            continue;
        }
        if (++number == firstNumber) {
            first = paragraph;
        }
        if (number == lastNumber) {
            last = paragraph;
            break;
        }
    }
    if (!last.isValid()) {
        m_status->setText(i18n("There is no paragraph %1 in the document body.", lastNumber));
        return;
    }
    int start = first.position();
    int end = last.position() + last.length() - 1;
    const QTextBlock previous = first.previous();
    const QTextBlock next = last.next();
    if (previous.isValid() && QTextCursor(previous).currentFrame() == root) {
        --start;
    } else if (next.isValid() && QTextCursor(next).currentFrame() == root) {
        end = next.position();
    }
    if (removeText(editor, start, end)) {
        m_status->setText(firstNumber == lastNumber ? i18n("Deleted paragraph %1. Use Undo to restore it.", firstNumber)
                                                   : i18n("Deleted paragraphs %1 to %2. Use Undo to restore them.", firstNumber, lastNumber));
    }
}

const QTextTable *KWAiAssistantDocker::targetBodyTable(KoTextEditor *editor) const
{
    QTextDocument *document = editor->document();
    const QTextTable *table = activeEditor() == editor ? editor->currentTable() : nullptr;
    if (!table) {
        for (auto *frame : document->rootFrame()->childFrames()) {
            if (const auto *candidate = qobject_cast<QTextTable *>(frame)) {
                if (table) {
                    m_status->setText(i18n("There are multiple tables. Place the cursor inside the table you want to use."));
                    return nullptr;
                }
                table = candidate;
            }
        }
    }
    if (!table || table->parentFrame() != document->rootFrame()) {
        m_status->setText(i18n("Place the cursor inside a table in the main document body."));
        return nullptr;
    }

    return table;
}

void KWAiAssistantDocker::insertDocumentDraft(KoTextEditor *editor, const QStringList &paragraphs, DraftPlacement placement)
{
    QTextDocument *document = editor->document();
    QTextCursor target(document);
    const bool append = placement == DraftPlacement::End;
    if (append) {
        target.movePosition(QTextCursor::End);
    } else if (placement == DraftPlacement::Cursor) {
        target.setPosition(editor->position());
    }
    if (!KoTextDocument(document).undoStack() || (append && target.currentFrame() != document->rootFrame())) {
        m_status->setText(i18n("The insertion point is unavailable. You can copy the draft from the preview."));
        return;
    }

    const int anchor = editor->anchor();
    const int position = editor->position();
    const int insertion = target.position();
    editor->setPosition(insertion);
    if (editor->position() != insertion || editor->isEditProtected()) {
        editor->setPosition(anchor);
        editor->setPosition(position, QTextCursor::KeepAnchor);
        m_status->setText(i18n("The insertion point is protected. You can copy the draft from the preview."));
        return;
    }

    editor->addCommand(std::make_unique<InsertDocumentDraftCommand>(document, insertion, paragraphs, append));
    if (placement == DraftPlacement::Start) {
        editor->setPosition(0);
        m_status->setText(i18n("Inserted the draft at the top of the document. Use Undo to revert it."));
    } else if (append) {
        m_status->setText(i18n("Appended the draft without bold. Use Undo to revert it."));
    } else {
        m_status->setText(i18n("Inserted the draft at the cursor. Use Undo to revert it."));
    }
}

void KWAiAssistantDocker::insertTables(int count, int rows, int columns, bool fillCells)
{
    if (count < 2 || count > 10 || rows < 1 || columns < 1 || count * rows * columns > 1000) {
        m_status->setText(i18n("Use 2 to 10 tables with a total of at most 1000 cells."));
        return;
    }
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor || activeEditor() != editor) {
        m_status->setText(i18n("Place the cursor in the main document body first."));
        return;
    }
    QTextDocument *document = editor->document();
    QTextCursor insertion(document);
    insertion.setPosition(editor->position());
    const QTextFrame *frame = insertion.currentFrame();
    if (qobject_cast<const QTextTable *>(frame)) {
        while (qobject_cast<const QTextTable *>(frame->parentFrame())) {
            frame = frame->parentFrame();
        }
        insertion.setPosition(frame->lastPosition() + 1);
    }
    auto *undo = KoTextDocument(document).undoStack();
    if (insertion.currentFrame() != document->rootFrame() || !undo || editor->isEditProtected()) {
        m_status->setText(i18n("Place the cursor in editable document text to insert the tables."));
        return;
    }
    const int originalPosition = editor->position();
    const int originalAnchor = editor->anchor();
    editor->setPosition(insertion.position());
    if (editor->position() != insertion.position() || editor->isEditProtected()) {
        editor->setPosition(originalAnchor);
        editor->setPosition(originalPosition, QTextCursor::KeepAnchor);
        m_status->setText(i18n("The insertion point is protected."));
        return;
    }

    const QStringList samples{i18n("A quiet morning"), i18n("The next chapter"), i18n("Notes from the workshop"),
                              i18n("A short walk home"), i18n("Plans for next week"), i18n("A bright afternoon"),
                              i18n("Ideas for the project"), i18n("A new perspective"), i18n("A useful example"),
                              i18n("The first draft"), i18n("A place to start"), i18n("A detail worth keeping")};

    const int undoIndex = undo->index();
    bool complete = true;
    undo->beginMacro(kundo2_i18n("Insert Tables"));
    for (int index = 0; index < count; ++index) {
        editor->insertTable(rows, columns);
        const QTextTable *table = editor->currentTable();
        if (!table) {
            complete = false;
            break;
        }
        if (fillCells) {
            for (int row = 0; row < rows; ++row) {
                for (int column = 0; column < columns; ++column) {
                    editor->setPosition(table->cellAt(row, column).firstPosition());
                    editor->insertText(samples.at(QRandomGenerator::global()->bounded(int(samples.size()))));
                }
            }
        }
        editor->setPosition(table->lastPosition() + 1);
    }
    undo->endMacro();
    if (!complete) {
        if (undo->index() > undoIndex) {
            undo->undo();
        }
        m_status->setText(i18n("Could not insert the complete set of tables at this position."));
        return;
    }
    m_status->setText(fillCells ? i18n("Inserted %1 tables and filled every cell. Use Undo to revert it.", count)
                                : i18n("Inserted %1 tables. Use Undo to revert it.", count));
}

void KWAiAssistantDocker::deleteTable()
{
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return;
    }

    const QTextTable *table = targetBodyTable(editor);
    if (!table) {
        return;
    }

    // Select the whole frame, including the markers around the cells.
    const int start = table->firstPosition() - 1;
    const int end = table->lastPosition() + 1;
    if (removeText(editor, start, end)) {
        m_status->setText(i18n("Deleted the table. Use Undo to restore it."));
    }
}

void KWAiAssistantDocker::replaceTextMatches(const QString &search, const QString &replacement, bool tableOnly)
{
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return;
    }
    if (search.isEmpty() || replacement.isEmpty()) {
        m_status->setText(i18n("Specify the text to find and its replacement."));
        return;
    }
    const QTextTable *table = tableOnly ? targetBodyTable(editor) : nullptr;
    if (tableOnly && !table) {
        return;
    }

    QTextDocument *document = editor->document();
    QList<TextRange> matches;
    auto flags = QTextDocument::FindFlags(QTextDocument::FindCaseSensitively);
    if (search.front().isLetterOrNumber() && search.back().isLetterOrNumber()) {
        flags |= QTextDocument::FindWholeWords;
    }
    const int start = table ? table->firstPosition() : 0;
    const int end = table ? table->lastPosition() : document->characterCount() - 1;
    auto match = document->find(search, start, flags);
    while (!match.isNull() && match.selectionEnd() <= end) {
        matches.append({match.selectionStart(), match.selectionEnd()});
        match = document->find(search, match, flags);
    }
    if (matches.isEmpty()) {
        m_status->setText(tableOnly ? i18n("The text was not found in the table.") : i18n("The text was not found in the document."));
        return;
    }
    if (!confirmDocumentChange(i18np("Replace %1 match with the requested text?", "Replace %1 matches with the requested text?", matches.size()))) {
        return;
    }

    const int anchor = editor->anchor();
    const int position = editor->position();
    for (const TextRange &range : matches) {
        editor->setPosition(range.end);
        editor->setPosition(range.start, QTextCursor::KeepAnchor);
        if (editor->anchor() != range.end || editor->position() != range.start || editor->isEditProtected()) {
            editor->setPosition(anchor);
            editor->setPosition(position, QTextCursor::KeepAnchor);
            m_status->setText(i18n("The matching text could not be selected for editing."));
            return;
        }
    }

    auto *undo = KoTextDocument(document).undoStack();
    if (!undo) {
        editor->setPosition(anchor);
        editor->setPosition(position, QTextCursor::KeepAnchor);
        m_status->setText(i18n("The matching text could not be edited."));
        return;
    }
    undo->beginMacro(kundo2_i18n("Replace Text"));
    for (auto it = matches.crbegin(); it != matches.crend(); ++it) {
        editor->setPosition(it->end);
        editor->setPosition(it->start, QTextCursor::KeepAnchor);
        editor->insertText(replacement);
    }
    undo->endMacro();
    m_status->setText(tableOnly
                          ? i18np("Replaced %1 match in the table. Use Undo to revert it.",
                                  "Replaced %1 matches in the table. Use Undo to revert it.", matches.size())
                          : i18np("Replaced %1 match in the document. Use Undo to revert it.",
                                  "Replaced %1 matches in the document. Use Undo to revert it.", matches.size()));
}

void KWAiAssistantDocker::copyTextBeforeTable()
{
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return;
    }
    const QTextTable *table = targetBodyTable(editor);
    if (!table) {
        return;
    }

    QStringList paragraphs;
    for (auto it = table->parentFrame()->begin(); !it.atEnd(); ++it) {
        const QTextBlock block = it.currentBlock();
        if (block.isValid() && block.position() > table->lastPosition()
            && !block.blockFormat().boolProperty(KoParagraphStyle::HiddenByTable)) {
            QString text = block.text();
            text.remove(QChar::ObjectReplacementCharacter);
            paragraphs.append(text);
        }
    }
    if (paragraphs.join(QString()).trimmed().isEmpty()) {
        m_status->setText(i18n("There is no body text after the table to copy."));
        return;
    }

    QTextCursor destination(editor->document());
    destination.setPosition(table->firstPosition() - 1);
    const int anchor = editor->anchor();
    const int position = editor->position();
    editor->setPosition(destination.position());
    if (editor->position() != destination.position() || editor->isEditProtected()) {
        editor->setPosition(anchor);
        editor->setPosition(position, QTextCursor::KeepAnchor);
        m_status->setText(i18n("The text before the table is protected."));
        return;
    }

    const QTextBlockFormat boundaryBlock = destination.blockFormat();
    const QTextCharFormat boundaryText = destination.charFormat();
    editor->beginEditBlock(kundo2_i18n("Copy Text Before Table"));
    destination.beginEditBlock();
    for (const QString &paragraph : paragraphs) {
        destination.insertBlock(QTextBlockFormat(), QTextCharFormat());
        destination.insertText(paragraph);
    }
    destination.insertBlock(boundaryBlock, boundaryText);
    destination.endEditBlock();
    editor->endEditBlock();
    m_status->setText(i18n("Copied the text before the table. Use Undo to revert it."));
}

void KWAiAssistantDocker::moveTableToStart()
{
    KoTextEditor *editor = canEditDocument() ? bodyEditor() : nullptr;
    if (!editor) {
        m_status->setText(i18n("Open an editable document first."));
        return;
    }

    const QTextTable *table = targetBodyTable(editor);
    if (!table) {
        return;
    }
    QTextDocument *document = editor->document();

    // Include both frame markers so that the fragment retains the table and its cell formats.
    const int start = table->firstPosition() - 1;
    const int end = table->lastPosition() + 1;
    if (start == 0) {
        m_status->setText(i18n("The table is already at the start of the document."));
        return;
    }

    const int originalPosition = editor->position();
    const int originalAnchor = editor->anchor();
    editor->setPosition(0);
    const bool destinationProtected = editor->isEditProtected(false);
    editor->setPosition(start);
    editor->setPosition(end, QTextCursor::KeepAnchor);
    const bool sourceProtected = editor->isEditProtected(false);
    editor->setPosition(originalAnchor);
    editor->setPosition(originalPosition, QTextCursor::KeepAnchor);
    if (destinationProtected || sourceProtected) {
        m_status->setText(i18n("The table or the start of the document is protected."));
        return;
    }

    QTextCursor source(document);
    source.setPosition(start);
    source.setPosition(end, QTextCursor::KeepAnchor);
    const QTextDocumentFragment fragment(source);
    editor->beginEditBlock(kundo2_i18n("Move Table"));
    source.beginEditBlock();
    source.removeSelectedText();
    source.setPosition(0);
    source.insertFragment(fragment);
    source.endEditBlock();
    editor->endEditBlock();
    editor->setPosition(1);
    m_status->setText(i18n("Moved the table to the start of the document. Use Undo to revert it."));
}

bool KWAiAssistantDocker::runTableAction(const QString &operation, const QString &text)
{
    KoTextEditor *editor = canEditDocument() ? activeEditor() : nullptr;
    if (!editor || editor->isEditProtected()) {
        return false;
    }
    if (operation == QStringLiteral("insert")) {
        if (text.trimmed().isEmpty()) {
            return runEditorCommand(QStringLiteral("table_dialog"), {});
        }
        static const QRegularExpression dimensions(QStringLiteral(R"(^\s*(\d{1,2})\s*[x×]\s*(\d{1,2})\s*$)"), QRegularExpression::CaseInsensitiveOption);
        const auto match = dimensions.match(text);
        const int rows = match.captured(1).toInt();
        const int columns = match.captured(2).toInt();
        if (rows < 1 || columns < 1 || rows * columns > 1000) {
            return false;
        }
        editor->insertTable(rows, columns);
    } else {
        static const QHash<QString, void (KoTextEditor::*)()> actions{
            {QStringLiteral("row_above"), &KoTextEditor::insertTableRowAbove},
            {QStringLiteral("row_below"), &KoTextEditor::insertTableRowBelow},
            {QStringLiteral("column_left"), &KoTextEditor::insertTableColumnLeft},
            {QStringLiteral("column_right"), &KoTextEditor::insertTableColumnRight},
            {QStringLiteral("delete_row"), &KoTextEditor::deleteTableRow},
            {QStringLiteral("delete_column"), &KoTextEditor::deleteTableColumn},
            {QStringLiteral("merge_cells"), &KoTextEditor::mergeTableCells},
            {QStringLiteral("split_cells"), &KoTextEditor::splitTableCells}};
        const auto method = actions.value(operation);
        if (!method || !editor->currentTable()) {
            return false;
        }
        (editor->*method)();
    }
    m_status->setText(i18n("Applied the table edit. Use Undo to revert it."));
    return true;
}

bool KWAiAssistantDocker::runEditorCommand(const QString &operation, const QString &text)
{
    if (!m_view || m_view->mainWindow()->rootView() != m_view) {
        return false;
    }
    if (operation == QStringLiteral("go_to_page")) {
        static const QRegularExpression pageNumber(QStringLiteral(R"(^\s*(?:page\s+)?(\d+)\s*$)"), QRegularExpression::CaseInsensitiveOption);
        bool ok = false;
        const int number = pageNumber.match(text).captured(1).toInt(&ok);
        if (!ok || number < 1) {
            return false;
        }
        const KWPage page = m_view->kwdocument()->pageManager()->page(number);
        if (!page.isValid()) {
            return false;
        }
        m_view->goToPage(page);
        return true;
    }
    if (operation == QStringLiteral("start_document") || operation == QStringLiteral("end_document")
        || operation == QStringLiteral("select_all") || operation == QStringLiteral("go_to_heading")
        || (operation == QStringLiteral("find") && !text.isEmpty())) {
        auto *editor = bodyEditor();
        if (!editor) {
            return false;
        }
        const int end = editor->document()->characterCount() - 1;
        if (operation == QStringLiteral("go_to_heading")) {
            if (text.isEmpty()) {
                return false;
            }
            for (QTextBlock block = editor->document()->begin(); block.isValid(); block = block.next()) {
                if (block.blockFormat().intProperty(KoParagraphStyle::OutlineLevel) > 0
                    && block.text().trimmed().compare(text, Qt::CaseInsensitive) == 0) {
                    editor->setPosition(block.position());
                    return true;
                }
            }
            m_status->setText(i18n("No heading with that text was found."));
        } else if (operation == QStringLiteral("find")) {
            const QTextCursor match = editor->document()->find(text);
            if (match.isNull()) {
                m_status->setText(i18n("The requested text was not found."));
                return true;
            }
            editor->setPosition(match.selectionStart());
            editor->setPosition(match.selectionEnd(), QTextCursor::KeepAnchor);
        } else {
            editor->setPosition(operation == QStringLiteral("end_document") ? end : 0);
            if (operation == QStringLiteral("select_all")) {
                editor->setPosition(end, QTextCursor::KeepAnchor);
            } else {
                const KWPage page = operation == QStringLiteral("end_document")
                    ? m_view->kwdocument()->pageManager()->last() : m_view->kwdocument()->pageManager()->begin();
                if (page.isValid()) {
                    m_view->goToPage(page);
                }
            }
        }
        return true;
    }
    if (operation == QStringLiteral("page_break") || operation == QStringLiteral("line_break")) {
        KoTextEditor *editor = canEditDocument() ? activeEditor() : nullptr;
        if (!editor || editor->isEditProtected()) {
            return false;
        }
        if (operation == QStringLiteral("page_break")) {
            editor->insertFrameBreak();
        } else {
            editor->insertText(QString(QChar::LineSeparator));
        }
        return true;
    }
    const auto *command = registeredCommand(operation);
    if (!command) {
        return false;
    }
    if (command->context != Document) {
        auto *editor = activeEditor();
        if (!canEditDocument() || !editor || editor->isEditProtected()) {
            m_status->setText(i18n("Place the cursor in editable text for this command."));
            return true;
        }
        if (command->context == Table && !editor->currentTable()) {
            m_status->setText(i18n("Place the cursor inside a table for this command."));
            return true;
        }
    }
    const QString id = QString::fromLatin1(command->actionId);
    QPointer<QAction> action = editorAction(id);
    if (!action || !action->isEnabled()) {
        m_status->setText(i18n("That Words command is unavailable in the current view."));
        return true;
    }
    if (command->confirm && !confirmDocumentChange(i18n("Save changes to the current document?"))) {
        return true;
    }
    if (!action || !action->isEnabled() || editorAction(id) != action) {
        m_status->setText(i18n("That Words command is no longer available."));
        return true;
    }
    if (command->checkState != Toggle && action->isCheckable()) {
        if (action->isChecked() == (command->checkState == On)) {
            m_status->setText(i18n("The requested setting is already active."));
            return true;
        }
    }
    m_status->setText(i18n("Ran Words command: %1.", action->text().remove(QLatin1Char('&'))));
    action->trigger();
    return true;
}
