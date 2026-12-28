/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2006-2009 Thomas Zander <zander@kde.org>
 * SPDX-FileCopyrightText: 2008 Thorsten Zachmann <zachmann@kde.org>
 * SPDX-FileCopyrightText: 2009 KO GmbH <cbo@kogmbh.com>
 * SPDX-FileCopyrightText: 2011 Mojtaba Shahi Senobari <mojtaba.shahi3000@gmail.com>
 * SPDX-FileCopyrightText: 2008, 2012 Pierre Stirnweiss <pstirnweiss@googlemail.org>
 * SPDX-FileCopyrightText: 2014 Denis Kuplyakov <dener.kup@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#ifndef KOTEXTTOOL_H
#define KOTEXTTOOL_H

#include "KoPointedAt.h"
#include "TextShape.h"

#include <KoBorder.h>
#include <KoTextCommandBase.h>
#include <KoTextEditor.h>
#include <KoToolBase.h>
#include <KoUnit.h>

#include <QClipboard>
#include <QHash>
#include <QPointer>
#include <QRectF>
#include <QTextBlock>
#include <QTextCursor>
#include <QTimer>

#include <TextEditingPluginContainer.h>

class InsertCharacter;
class KoChangeTracker;
class KoCharacterStyle;
class KoColor;
class KoColorPopupAction;
class KoParagraphStyle;
class KoStyleManager;
class KoTableStyle;
class KoTextEditor;
class UndoTextCommand;

class QAction;
class KActionMenu;
class KoFontFamilyAction;
class FontSizeAction;

class KUndo2Command;

class QDrag;
class QMimeData;

class MockCanvas;
class TextToolSelection;

/**
 * This is the tool for the text-shape (which is a flake-based plugin).
 */
class TextTool : public KoToolBase, public KoUndoableTool
{
    Q_OBJECT
public:
    explicit TextTool(KoCanvasBase *canvas);
#ifndef NDEBUG
    explicit TextTool(MockCanvas *canvas);
#endif
    ~TextTool() override;

    /// reimplemented from superclass
    void paint(QPainter &painter, const KoViewConverter &converter) override;

    /// reimplemented from superclass
    void mousePressEvent(KoPointerEvent *event) override;
    /// reimplemented from superclass
    void mouseDoubleClickEvent(KoPointerEvent *event) override;
    /// reimplemented from superclass
    void mouseTripleClickEvent(KoPointerEvent *event) override;
    /// reimplemented from superclass
    void mouseMoveEvent(KoPointerEvent *event) override;
    /// reimplemented from superclass
    void mouseReleaseEvent(KoPointerEvent *event) override;
    /// reimplemented from superclass
    void shortcutOverrideEvent(QKeyEvent *event) override;
    /// reimplemented from superclass
    void keyPressEvent(QKeyEvent *event) override;
    /// reimplemented from superclass
    void keyReleaseEvent(QKeyEvent *event) override;

    /// reimplemented from superclass
    void activate(ToolActivation toolActivation, const QSet<KoShape *> &shapes) override;
    /// reimplemented from superclass
    void deactivate() override;
    /// reimplemented from superclass
    void copy() const override;

    /// reimplemented from KoUndoableTool
    void setAddUndoCommandAllowed(bool allowed) override
    {
        m_allowAddUndoCommand = allowed;
    }

    /// reimplemented
    void deleteSelection() override;
    /// reimplemented from superclass
    void cut() override;
    /// reimplemented from superclass
    bool paste() override;
    /// reimplemented from superclass
    QStringList supportedPasteMimeTypes() const override;
    /// reimplemented from superclass
    void dragMoveEvent(QDragMoveEvent *event, const QPointF &point) override;
    /// reimplemented from superclass
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    /// reimplemented from superclass
    void dropEvent(QDropEvent *event, const QPointF &point) override;

    /// reimplemented from superclass
    void repaintDecorations() override;

    /// reimplemented from superclass
    KoToolSelection *selection() override;
    /// reimplemented from superclass
    QList<QPointer<QWidget>> createOptionWidgets() override;

    /// reimplemented from superclass
    QVariant inputMethodQuery(Qt::InputMethodQuery query, const KoViewConverter &converter) const override;
    /// reimplemented from superclass
    void inputMethodEvent(QInputMethodEvent *event) override;

    /// The following two methods allow an undo/redo command to tell the tool, it will modify the QTextDocument and wants to be parent of the undo/redo commands
    /// resulting from these changes.

    void startEditing(KUndo2Command *command);

    void stopEditing();

    void setShapeData(KoTextShapeData *data);

    QRectF caretRect(QTextCursor *cursor, bool *upToDate = nullptr) const;

    QRectF textRect(QTextCursor &cursor) const;

    /// The format of the table the cursor is in, or an empty format when the
    /// cursor is not inside a table.
    QTextTableFormat currentTableFormat() const;
    /// True when the cursor is inside a table.
    bool cursorInTable() const;

    /// Shades the selected cells (or the cell under the cursor) with \a brush.
    void setTableCellBackground(const QBrush &brush);

    /// Applies \a style, a named table style, to the table the cursor is in.
    void applyTableStyle(KoTableStyle *style);

    /// The looks offered by the Table Styles gallery of the table tab.
    enum TableLook { PlainLook, GridLook, LightGridLook, BandedLook, HeaderLook, EmphasisLook };

    /// Applies one of the built in table looks: shading and borders for the
    /// whole table, as one undoable change.
    void applyTableLook(int look);

    /// The border presets offered by the Borders dropdown of the table tab.
    enum TableBorderPreset { AllBorders, OutsideBorders, InsideBorders, NoBorders };

    /// Opens the dialog that changes the table's alignment and width.
    void formatTable();

    /// Aligns the table under the cursor within the text area.
    void setTableAlignment(Qt::Alignment alignment);
    void setTableAutoFit(bool window);
    Q_INVOKABLE bool splitTableAtRow(int row);
    Q_INVOKABLE bool sortTableRows(int column, bool descending, bool keepHeader);
    Q_INVOKABLE bool applyNamedTableLook(const QString &name);

    /// Applies one of the border presets (all, outside, inside or none) to the
    /// selected cells, or to the whole table when nothing is selected.
    void applyTableBorderPreset(int preset);

    /// The pen that the border tools and the border painter use.
    KoBorder::BorderData tableBorderPen() const;
    /// Changes the pen the border tools and the border painter use.
    void setTableBorderPen(const KoBorder::BorderData &data);
    /// Turns the border painter on or off; while it is on, clicking a cell
    /// edge paints the pen's border onto it.
    void setTableBorderPainterActive(bool active);

    /// Shows the handle that moves the table the cursor is in, or hides it when
    /// the cursor is not in a table.
    void updateTableHandle();
    /// Called by the handle when it is dragged; the delta is in widget pixels.
    void beginTableHandleDrag();
    void dragTableHandle(const QPoint &deltaPixels);
    void endTableHandleDrag();


protected:
    virtual void createActions();
    TextShape *textShape()
    {
        return m_textShape;
    }

    friend class SimpleParagraphWidget;
    friend class ParagraphSettingsDialog;

    KoTextEditor *textEditor()
    {
        return m_textEditor.data();
    }

public Q_SLOTS:
    /// Insert comment to document.
    void insertAnnotation();
    /// start the textedit-plugin.
    void startTextEditingPlugin(const QString &pluginId);
    /// reimplemented from KoToolBase
    void canvasResourceChanged(int key, const QVariant &res) override;

Q_SIGNALS:
    /// emitted every time a different styleManager is set.
    void styleManagerChanged(KoStyleManager *manager);
    /// emitted every time a caret move leads to a different character format being under the caret
    void charFormatChanged(const QTextCharFormat &format, const QTextCharFormat &refBlockCharFormat);
    /// emitted every time a caret move leads to a different paragraph format being under the caret
    void blockFormatChanged(const QTextBlockFormat &format);
    /// emitted every time a caret move leads to a different paragraph format being under the caret
    void blockChanged(const QTextBlock &block);
    /// emitted when the table under the cursor, or its formatting, may have changed
    void tableStateChanged();

private Q_SLOTS:
    /// inserts new paragraph and includes it into the new section
    void insertNewSection();
    /// configures params of the current section
    void configureSection();
    /// inserts paragraph between sections bounds
    void splitSections();
    /// paste text from the clipboard without formatting
    void pasteAsText();
    /// make the selected text bold or not
    void bold(bool);
    /// make the selected text italic or not
    void italic(bool);
    /// underline of the selected text
    void underline(bool underline);
    /// strikethrough of the selected text
    void strikeOut(bool strikeOut);
    /// insert a non breaking space at the caret position
    void nonbreakingSpace();
    /// insert a non breaking hyphen at the caret position
    void nonbreakingHyphen();
    /// insert a soft hyphen at the caret position
    void softHyphen();
    /// insert a linebreak at the caret position
    void lineBreak();
    /// force the remainder of the text into the next page
    void insertFrameBreak();
    /// align all of the selected text left
    void alignLeft();
    /// align all of the selected text right
    void alignRight();
    /// align all of the selected text centered
    void alignCenter();
    /// align all of the selected text block-justified
    void alignBlock();
    /// make the selected text switch to be super-script
    void superScript(bool);
    /// make the selected text switch to be sub-script
    void subScript(bool);
    /// move the paragraph indent of the selected text to be less (left on LtR text)
    void decreaseIndent();
    /// move the paragraph indent of the selected text to be more (right on LtR text)
    void increaseIndent();
    /// Increase the font size. This will preserve eventual difference in font size within the selection.
    void increaseFontSize();
    /// Decrease font size. See above.
    void decreaseFontSize();
    /// Set font family
    void setFontFamily(const QString &);
    /// Set Font size
    void setFontSize(qreal size);
    /// see KoTextEditor::insertIndexMarker
    void insertIndexMarker();
    /// shows a dialog to insert a table
    void insertTable();
    /// insert a table of given dimensions
    void insertTableQuick(int rows, int columns);
    /// insert a row above
    void insertTableRowAbove();
    /// insert a row below
    void insertTableRowBelow();
    /// insert a column left
    void insertTableColumnLeft();
    /// insert a column right
    void insertTableColumnRight();
    /// delete a column
    void deleteTableColumn();
    /// delete a row
    void deleteTableRow();
    /// merge table cells
    void mergeTableCells();
    /// split previous merged table cells
    void splitTableCells();
    /// format the table border (enter table pen mode)
    void setTableBorderData(const KoBorder::BorderData &data);
    /// shows a dialog to alter the paragraph properties
    void formatParagraph();
    /// select all text in the current document.
    void selectAll();
    /// select the whole table the cursor is in.
    void selectTable();
    /// show the style manager
    void showStyleManager(int styleId = -1);
    /// change color of a selected text
    void setTextColor(const KoColor &color);
    /// change background color of a selected text
    void setBackgroundColor(const KoColor &color);
    /// Enable or disable auto-resize
    void setAutoResize(bool enabled);
    /// Enable or disable grow-width-to-fit-text.
    void setGrowWidthToFit(bool enabled);
    /// Enable or disable grow-height-to-fit-text.
    void setGrowHeightToFit(bool enabled);
    /// Enable or disable shrink-to-fit-text.
    void setShrinkToFit(bool enabled);
    /// set Paragraph style of current selection. Existing style will be completely overridden.
    void setStyle(KoParagraphStyle *syle);
    /// set the characterStyle of the current selection. see above.
    void setStyle(KoCharacterStyle *style);
    /// set the level of current selected list
    void setListLevel(int level);

    /// slot to call when a series of commands is started that together need to become 1 undo action.
    void startMacro(const QString &title);
    /// slot to call when a series of commands has ended that together should be 1 undo action.
    void stopMacro();

    /// show the insert special character docker.
    void insertSpecialCharacter();
    /// insert string
    void insertString(const QString &string);

    void selectFont();
    void shapeAddedToCanvas();

    void blinkCaret();
    void relayoutContent();

    // called when the m_textShapeData has been deleted.
    void shapeDataRemoved();

    // Show tooltip with editing info
    void showEditTip();

    /// print debug about the details of the text document
    void debugTextDocument();
    /// print debug about the details of the styles on the current text document
    void debugTextStyles();

    void ensureCursorVisible(bool moveView = true);

    void createStyleFromCurrentBlockFormat(const QString &name);
    void createStyleFromCurrentCharFormat(const QString &name);

    void testSlot(bool);

    /// change block text direction
    void textDirectionChanged();

    void updateActions();

protected Q_SLOTS:
    /// returns the focus to canvas when styles are selected in the optionDocker
    void returnFocusToCanvas();

private:
    void repaintCaret();
    void repaintSelection();
    bool showsTextBoxOutline() const;
    void repaintTextBoxOutline() const;
    KoPointedAt hitTest(const QPointF &point) const;
    bool isEditingGroupedShapeAt(const QPointF &point) const;
    void updateStyleManager();
    void updateSelectedShape(const QPointF &point, bool noDocumentChange);
    void updateSelectionHandler();
    void editingPluginEvents();
    void finishedWord();
    void finishedParagraph();
    void startingSimpleEdit();
    void characterInserted();
    void runUrl(KoPointerEvent *event, QString &url);
    void smartLookup();
    void useTableBorderCursor();

    QWidget *ensureMiniToolbar();
    void showMiniToolbar();
    void hideMiniToolbar();
    void positionMiniToolbar();

    QMimeData *generateMimeData() const;

    TextEditingPluginContainer *textEditingPluginContainer();

private:
    friend class UndoTextCommand;
    friend class ChangeTracker;
    friend class TextCutCommand;
    friend class ShowChangesCommand;

    TextShape *m_textShape; // where caret of m_textEditor currently is
    KoTextShapeData *m_textShapeData; // where caret of m_textEditor currently is
    QPointer<KoTextEditor> m_textEditor;
    void updateWordCompletion();
    void dismissWordCompletion();
    void showWordCompletion();
    QStringList m_wordCompletions;
    int m_wordCompletionIndex = 0;
    int m_wordCompletionPrefixLength = 0;
    int m_wordCompletionPosition = -1;
    int m_wordCompletionRevision = -1;
    QPointer<KoTextEditor> m_oldTextEditor;
    KoChangeTracker *m_changeTracker;
    KoUnit m_unit;
    bool m_allowActions;
    bool m_allowAddUndoCommand;
    bool m_allowResourceManagerUpdates;
    int m_prevCursorPosition; /// used by editingPluginEvents
    int m_prevMouseSelectionStart, m_prevMouseSelectionEnd;

    QTimer m_caretTimer;
    /// Keeps the table move handle on the corner of the table it belongs to.
    QTimer m_tableHandleTimer;
    bool m_caretTimerState;
    QAction *m_actionPasteAsText;
    QAction *m_actionFormatPainter = nullptr;
    QTextCharFormat m_painterFormat;
    QAction *m_actionFormatBold;
    QAction *m_actionFormatItalic;
    QAction *m_actionFormatUnderline;
    QAction *m_actionFormatStrikeOut;
    QAction *m_actionAlignLeft;
    QAction *m_actionAlignRight;
    QAction *m_actionAlignCenter;
    QAction *m_actionAlignBlock;
    QAction *m_actionFormatSuper;
    QAction *m_actionFormatSub;
    QAction *m_actionFormatIncreaseIndent;
    QAction *m_actionFormatDecreaseIndent;
    QAction *m_autoResizeAction;
    QAction *m_growWidthAction;
    QAction *m_growHeightAction;
    QAction *m_shrinkToFitAction;
    QAction *m_actionChangeDirection;
    QAction *m_actionInsertSection;
    QAction *m_actionConfigureSection;
    QAction *m_actionSplitSections;
    KActionMenu *m_variableMenu;

    FontSizeAction *m_actionFormatFontSize;
    KoFontFamilyAction *m_actionFormatFontFamily;
    KoColorPopupAction *m_actionFormatTextColor;
    KoColorPopupAction *m_actionFormatBackgroundColor;

    KUndo2Command *m_currentCommand; // this command will be the direct parent of undoCommands generated as the result of QTextDocument changes

    bool m_currentCommandHasChildren;

    InsertCharacter *m_specialCharacterDocker;

    QPointer<TextEditingPluginContainer> m_textEditingPlugins;

    bool m_textTyping;
    bool m_textDeleting;

    QTimer m_editTipTimer;
    KoPointedAt m_editTipPointedAt;
    QPoint m_editTipPos;

    bool m_delayedEnsureVisible;
    TextToolSelection *m_toolSelection;
    QPointer<QWidget> m_miniToolbar;

    KoPointedAt m_tableDragInfo;
    bool m_tableDraggedOnce;
    bool m_tableDragWithShift;
    QPointF m_draggingOrigin;
    qreal m_dx;
    qreal m_dy;
    bool m_tablePenMode;

    /// The table the user pressed inside of with the whole table selected. A
    /// mouse move beyond the drag distance turns this into a table move.
    bool m_tableMovePending;

    /// The widget that is dragged to move the table the cursor is in.
    QPointer<QWidget> m_tableHandle;
    QTextCursor m_tableHandleCursor;
    QPointF m_tableHandleStart;
    bool m_tableHandleDragging;
    /// True while the mouse is actually dragging a table to a new position.
    bool m_tableMoveMode;
    /// Cursor pointing inside the table being moved, so the table can be looked
    /// up again even after the document has been relaid out.
    QTextCursor m_tableMoveCursor;
    /// Press position and table offset at the time of the press, in document points.
    QPointF m_tableMoveOrigin;
    QPointF m_tableMoveStart;
    KoBorder::BorderData m_tablePenBorderData;
    mutable QRectF m_lastImMicroFocus;

    bool m_clickWithinSelection;
    QDrag *m_drag;
    QAbstractTextDocumentLayout::Selection m_preDragSelection;
};

#endif
