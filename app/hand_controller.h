#pragma once

// The bridge between QML and the Qt-free AppModel (app/logic/app_model.h). QML reads one
// `screen` map and calls the invokable methods; it never changes hand state itself. Advice
// results arrive from the worker thread and are handed to the UI thread with a queued call.

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace poker::app {
class AppModel;
}

class HandController : public QObject {
    Q_OBJECT
    QML_ELEMENT

    // Database file; empty means the standard app data location. ":memory:" is for tests.
    Q_PROPERTY(QString databasePath READ databasePath WRITE setDatabasePath NOTIFY databasePathChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(QString startupError READ startupError NOTIFY readyChanged)
    Q_PROPERTY(QStringList dataErrors READ dataErrors NOTIFY readyChanged)
    // Set when the last session ended in the middle of a hand: handNumber, eventCount, startedAt.
    Q_PROPERTY(QVariantMap resumeOffer READ resumeOffer NOTIFY resumeOfferChanged)
    Q_PROPERTY(QVariantMap screen READ screen NOTIFY screenChanged)
    // Kinds of step for the edit dialog: id and label.
    Q_PROPERTY(QVariantList eventKinds READ eventKinds CONSTANT)

public:
    explicit HandController(QObject* parent = nullptr);
    ~HandController() override;

    QString databasePath() const { return databasePath_; }
    void setDatabasePath(const QString& path);
    bool ready() const { return model_ != nullptr; }
    QString startupError() const { return startupError_; }
    QStringList dataErrors() const { return dataErrors_; }
    QVariantMap resumeOffer() const { return resumeOffer_; }
    QVariantMap screen() const { return screen_; }
    QVariantList eventKinds() const;

    // Opens the database and loads the data files. Called once by the screen.
    Q_INVOKABLE void start();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void declineResume();
    // Keys: players, smallBlind, bigBlind, ante, stack, heroSeat and button (1-based), names
    // (one per seat; hero's is ignored). Returns why the table cannot start, or "".
    Q_INVOKABLE QString startTable(const QVariantMap& setup);

    // A key press from QML; true when it was used.
    Q_INVOKABLE bool handleKey(int key, const QString& text, int modifiers);
    Q_INVOKABLE void pickRank(int rank);
    Q_INVOKABLE void pickSuit(int suit);
    Q_INVOKABLE void fold();
    Q_INVOKABLE void checkOrCall();
    Q_INVOKABLE void raise();
    Q_INVOKABLE void selectChip(int index);
    Q_INVOKABLE void setAmountText(const QString& text);
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void escape();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void selectSeat(int seat);

    // Timeline editing, table tools and the command palette.
    Q_INVOKABLE void selectStep(int index);
    Q_INVOKABLE void editStep(int index);      // -1: the selected step
    Q_INVOKABLE void insertBefore(int index);  // -1: the selected step
    Q_INVOKABLE void deleteStep(int index);    // -1: the selected step
    Q_INVOKABLE void openTool(const QString& kind);  // "button", "blinds", "sit", "stand", "rebuy"
    Q_INVOKABLE void openPalette();
    // Opens the palette with a player command for the selected player: "rename", "merge", "reset".
    Q_INVOKABLE void openPlayerCommand(const QString& command);
    // Notes: a manual note for the selected player (returns why not, or ""); delete a note.
    Q_INVOKABLE QString addNote(const QString& text);
    Q_INVOKABLE void deleteNote(qint64 noteId);
    // Opens the palette with "end <tracked stack>" (End session).
    Q_INVOKABLE void openEndSession();
    // Refreshes time-dependent text (session time).
    Q_INVOKABLE void tick();
    // For --demo only: waits for the pending advice (so the demo logs it like a real session).
    void waitForAdvice(int milliseconds);
    // Study review (M10b).
    Q_INVOKABLE void openReview();
    Q_INVOKABLE void closeReview();
    Q_INVOKABLE void reviewOpenHand(int row);
    Q_INVOKABLE void reviewSelectDecision(int index);
    Q_INVOKABLE void reviewStep(int delta);
    Q_INVOKABLE void reviewSetDifferedOnly(bool only);
    Q_INVOKABLE void reviewRecomputeOutdated();
    Q_INVOKABLE void setDraftField(const QString& key, const QString& value);
    Q_INVOKABLE void setCommand(const QString& text);
    Q_INVOKABLE void applyEdit();
    Q_INVOKABLE void closeEditor();

signals:
    void databasePathChanged();
    void readyChanged();
    void resumeOfferChanged();
    void screenChanged();

private:
    void refresh();
    template <class F>
    void run(F&& f);

    QString databasePath_;
    QString startupError_;
    QStringList dataErrors_;
    QVariantMap resumeOffer_;
    QVariantMap screen_;
    std::unique_ptr<poker::app::AppModel> model_;
};
