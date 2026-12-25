/* SPDX-License-Identifier: LGPL-2.0-or-later */

#ifndef KWAiAssistantDocker_h
#define KWAiAssistantDocker_h

#include <QDockWidget>
#include <QPointer>

#include <optional>

class KWView;
class QAction;
class KoCanvasBase;
class KoTextEditor;
class QCheckBox;
class QDeadlineTimer;
class QLabel;
class QLineEdit;
class QMainWindow;
class QNetworkAccessManager;
class QNetworkReply;
class QPlainTextEdit;
class QPushButton;
class QTextDocument;
class QTextTable;
class QUrl;
class QJsonObject;
class QJsonArray;

class KWAiAssistantDocker : public QDockWidget
{
public:
    KWAiAssistantDocker(KWView *view, KoCanvasBase *canvas, QMainWindow *parent);

private:
    void send();
    void sendToModel(const QUrl &endpoint, const QString &prompt);
#ifdef Q_OS_WIN
    void waitForBundledServer(const QUrl &endpoint, const QString &prompt, QDeadlineTimer deadline);
#endif
    QString documentContext() const;
    QString retrieveDocumentPassages(const QString &query) const;
    void routeCommand(const QUrl &endpoint, const QString &prompt);
    enum class DraftPlacement { End, Start, Cursor };
    struct DocumentDraft {
        DraftPlacement placement;
        int paragraphCount;
    };
    struct TableDraft {
        int cellPosition;
        bool append;
        int minimumLines;
        int maximumLines;
    };
    void request(const QUrl &endpoint,
                 QString prompt,
                 bool includeSelection,
                 KoTextEditor *explicitEditor = nullptr,
                 std::optional<TableDraft> tableDraft = std::nullopt,
                 std::optional<DocumentDraft> documentDraft = std::nullopt);
    void apply();
    void insertImage();
    int inlinePicturePosition(QTextDocument *document) const;
    void insertTextAfterPicture(int picturePosition, const QString &text);
    bool insertNewlineAfterNumberedParagraph(const QString &prompt);
    bool formatNumberedParagraph(const QString &prompt);
    bool runDocumentAction(const QJsonObject &decision, const QString &prompt, int picturePosition);
    QJsonArray documentActionNames(KoTextEditor *editor, const QString &prompt) const;
    QAction *editorAction(const QString &id) const;
    bool runRegisteredCommand(const QString &prompt);
    void showCommandInventory();
    bool confirmDocumentChange(const QString &message);
    bool runTextAction(const QString &action, const QString &operation, const QString &target, const QString &text, int picturePosition, int paragraphNumber = 0);
    void previewRewrite(const QUrl &endpoint, const QString &prompt, const QString &target);
    const QTextTable *targetBodyTable(KoTextEditor *editor) const;
    void insertDocumentDraft(KoTextEditor *editor, const QStringList &paragraphs, DraftPlacement placement);
    void insertTables(int count, int rows, int columns, bool fillCells);
    void deleteTable();
    void replaceTextMatches(const QString &search, const QString &replacement, bool tableOnly);
    void copyTextBeforeTable();
    void moveTableToStart();
    bool runTableAction(const QString &operation, const QString &text);
    bool runEditorCommand(const QString &operation, const QString &text);
    void removeFirstLine(int count = 1);
    void removeNumberedParagraphs(int firstNumber, int lastNumber);
    void removeSelectedParagraphs();
    void removeLastParagraph();
    bool removeText(KoTextEditor *editor, int start, int end);
    bool canEditDocument() const;
    KoTextEditor *bodyEditor() const;
    KoTextEditor *activeEditor() const;

    const QPointer<KWView> m_view;
    KoCanvasBase *const m_canvas;
    QLineEdit *m_endpoint;
    QCheckBox *m_includeSelection;
    QPlainTextEdit *m_prompt;
    QPlainTextEdit *m_response;
    QLabel *m_status;
    QPushButton *m_send;
    QPushButton *m_cancel;
    QPushButton *m_apply;
    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
    QPointer<KoTextEditor> m_target;
    int m_revision = 0;
    int m_position = 0;
    int m_anchor = 0;
    bool m_cancelled = false;
    bool m_bodyTarget = false;
};

#endif
