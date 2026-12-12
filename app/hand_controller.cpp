#include "hand_controller.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QVariantList>

#include <exception>

#include "app/logic/app_model.h"

using namespace poker;
using namespace poker::app;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QVariantList cards(const std::vector<CardView>& list) {
    QVariantList out;
    for (const CardView& c : list) out.append(QVariantMap{{"text", q(c.text)}, {"red", c.red}, {"pending", c.pending}});
    return out;
}

QString expectName(Expect e) {
    switch (e) {
        case Expect::NoHand: return "nohand";
        case Expect::Conflict: return "conflict";
        case Expect::Posts: return "posts";
        case Expect::HeroCards: return "herocards";
        case Expect::Action: return "action";
        case Expect::Board: return "board";
        case Expect::ShowCards: return "showcards";
        case Expect::AwardPot: return "awardpot";
        case Expect::Complete: return "complete";
    }
    return {};
}

QString adviceState(AdviceView::State s) {
    switch (s) {
        case AdviceView::State::Empty: return "empty";
        case AdviceView::State::Computing: return "computing";
        case AdviceView::State::Ready: return "ready";
        case AdviceView::State::Error: return "error";
    }
    return {};
}

QVariantList seatList(const std::vector<SeatView>& list) {
    QVariantList seats;
    for (const SeatView& s : list) {
        seats.append(QVariantMap{{"seat", s.seat},           {"slot", s.slot},         {"occupied", s.occupied},
                                 {"name", q(s.name)},        {"position", q(s.position)}, {"stack", q(s.stack)},
                                 {"action", q(s.action)},    {"hero", s.hero},         {"folded", s.folded},
                                 {"allIn", s.allIn},         {"toAct", s.toAct},       {"button", s.button},
                                 {"selected", s.selected},   {"sittingOut", s.sittingOut}, {"hint", q(s.hint)}, {"cards", cards(s.cards)}});
    }
    return seats;
}

QVariantMap reviewMap(const ReviewView& r) {
    QVariantList rows;
    for (const ReviewRowView& row : r.rows) {
        rows.append(QVariantMap{{"handId", QVariant::fromValue<qint64>(row.handId)},
                                {"title", q(row.title)},
                                {"cards", q(row.cards)},
                                {"result", q(row.result)},
                                {"decisions", q(row.decisions)},
                                {"differed", row.differed},
                                {"negative", row.negative},
                                {"selected", row.selected},
                                {"open", row.open}});
    }
    QVariantList decisions;
    for (const ReviewDecisionView& d : r.decisions) {
        decisions.append(QVariantMap{{"title", q(d.title)},     {"advice", q(d.advice)},   {"mix", q(d.mix)},
                                     {"equity", q(d.equity)},   {"reason", q(d.reason)},   {"label", q(d.label)},
                                     {"yours", q(d.yours)},     {"verdict", q(d.verdict)}, {"differed", d.differed},
                                     {"sizeDiffers", d.sizeDiffers}, {"recomputed", d.recomputed},
                                     {"outdated", d.outdated},  {"selected", d.selected}});
    }
    return QVariantMap{{"open", r.open},
                       {"rows", rows},
                       {"selectedRow", r.selectedRow},
                       {"differedOnly", r.differedOnly},
                       {"listTitle", q(r.listTitle)},
                       {"emptyText", q(r.emptyText)},
                       {"handOpen", r.handOpen},
                       {"handTitle", q(r.handTitle)},
                       {"handSub", q(r.handSub)},
                       {"stepText", q(r.stepText)},
                       {"decision", r.decision},
                       {"decisions", decisions},
                       {"potText", q(r.potText)},
                       {"board", cards(r.board)},
                       {"seats", seatList(r.seats)},
                       {"help", q(r.help)}};
}

QVariantMap toVariant(const ScreenView& v) {
    const QVariantList seats = seatList(v.seats);
    QVariantList timeline;
    for (const TimelineItem& t : v.timeline) {
        timeline.append(QVariantMap{{"text", q(t.text)},
                                    {"selected", t.selected},
                                    {"adjusted", t.adjusted},
                                    {"originalText", q(t.originalText)},
                                    {"conflict", t.conflict},
                                    {"notApplied", t.notApplied}});
    }
    const AdviceView& a = v.advice;
    QStringList notes;
    for (const auto& n : a.confidenceNotes) notes.append(q(n));
    const QVariantMap advice{{"state", adviceState(a.state)},
                             {"stale", a.stale},
                             {"message", q(a.message)},
                             {"headline", q(a.headline)},
                             {"mix", q(a.mix)},
                             {"confidence", q(a.confidence)},
                             {"confidenceNotes", notes},
                             {"reason", q(a.reason)},
                             {"tendency", q(a.tendency)},
                             {"placeholderNote", q(a.placeholderNote)},
                             {"recommended", q(a.recommended)},
                             {"hasEquity", a.hasEquity},
                             {"equity", a.equity},
                             {"equityText", q(a.equityText)},
                             {"equityDetail", q(a.equityDetail)},
                             {"hasRequired", a.hasRequired},
                             {"required", a.required},
                             {"requiredText", q(a.requiredText)},
                             {"requiredLabel", q(a.requiredLabel)}};
    QVariantList chips;
    for (const ChipView& c : v.action.chips) chips.append(QVariantMap{{"text", q(c.text)}, {"selected", c.selected}});
    const ActionView& act = v.action;
    const QVariantMap action{{"active", act.active},
                             {"header", q(act.header)},
                             {"actor", q(act.actor)},
                             {"prompt", q(act.prompt)},
                             {"canFold", act.canFold},
                             {"canCheckCall", act.canCheckCall},
                             {"canRaise", act.canRaise},
                             {"checkCallText", q(act.checkCallText)},
                             {"raiseText", q(act.raiseText)},
                             {"raising", act.raising},
                             {"chips", chips},
                             {"amountLabel", q(act.amountLabel)},
                             {"amountText", q(act.amountText)},
                             {"hint", q(act.hint)}};
    QVariantList suits;
    for (const bool enabled : v.picker.suitEnabled) suits.append(enabled);
    const QVariantMap picker{{"active", v.picker.active},
                             {"inUse", q(v.picker.inUse)},
                             {"pendingRank", v.picker.pendingRank},
                             {"suitEnabled", suits},
                             {"pending", cards(v.picker.pending)}};
    const EditorView& e = v.editor;
    QVariantList fields;
    for (const FieldView& f : e.fields) fields.append(QVariantMap{{"key", q(f.key)}, {"label", q(f.label)}, {"value", q(f.value)}});
    QStringList fixes;
    for (const auto& f : e.fixes) fixes.append(q(f));
    const QVariantMap editor{{"open", e.open},
                             {"palette", e.palette},
                             {"op", q(e.op)},
                             {"title", q(e.title)},
                             {"kind", q(e.kind)},
                             {"fields", fields},
                             {"command", q(e.command)},
                             {"error", q(e.error)},
                             {"oldText", q(e.oldText)},
                             {"newText", q(e.newText)},
                             {"potText", q(e.potText)},
                             {"adviceBefore", q(e.adviceBefore)},
                             {"adviceAfter", q(e.adviceAfter)},
                             {"adviceComputing", e.adviceComputing},
                             {"statsText", q(e.statsText)},
                             {"note", q(e.note)},
                             {"fixes", fixes},
                             {"conflictText", q(e.conflictText)},
                             {"canApply", e.canApply},
                             {"applyText", q(e.applyText)}};
    QStringList statChips;
    for (const auto& chip : v.stats.chips) statChips.append(q(chip));
    QVariantList playerNotes;
    for (const NoteView& n : v.stats.notes) {
        playerNotes.append(QVariantMap{{"id", QVariant::fromValue<qint64>(n.id)}, {"title", q(n.title)}, {"text", q(n.text)}, {"automatic", n.automatic}});
    }
    const QVariantMap profit{{"known", v.profit.known},
                             {"text", q(v.profit.text)},
                             {"sub", q(v.profit.sub)},
                             {"negative", v.profit.negative}};
    const QVariantMap stats{{"handsText", q(v.stats.handsText)},
                            {"notes", playerNotes},
                            {"notesText", q(v.stats.notesText)},
                            {"canAddNote", v.stats.canAddNote},
                            {"chips", statChips},
                            {"usedText", q(v.stats.usedText)},
                            {"emptyText", q(v.stats.emptyText)},
                            {"playerName", q(v.stats.playerName)}};
    return QVariantMap{{"hasHand", v.hasHand},
                       {"review", reviewMap(v.review)},
                       {"stats", stats},
                       {"profit", profit},
                       {"editor", editor},
                       {"selectedStep", v.selectedStep},
                       {"expect", expectName(v.expect)},
                       {"tableText", q(v.tableText)},
                       {"streetText", q(v.streetText)},
                       {"potText", q(v.potText)},
                       {"board", cards(v.board)},
                       {"seats", seats},
                       {"timelineTitle", q(v.timelineTitle)},
                       {"timeline", timeline},
                       {"advice", advice},
                       {"action", action},
                       {"picker", picker},
                       {"message", q(v.message)},
                       {"selectedSeat", v.selectedSeat},
                       {"notesTitle", q(v.notesTitle)}};
}

std::optional<std::string> readResource(const std::string& path) {
    QFile file(":/data/" + q(path));
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    return file.readAll().toStdString();
}

}  // namespace

HandController::HandController(QObject* parent) : QObject(parent) { screen_ = toVariant(ScreenView{}); }

HandController::~HandController() { model_.reset(); }

void HandController::setDatabasePath(const QString& path) {
    if (path == databasePath_) return;
    databasePath_ = path;
    emit databasePathChanged();
}

void HandController::start() {
    if (model_) return;
    QString path = databasePath_;
    // Your charts (docs/charts.md) load only with the app's own database, so tests and demos
    // (which pass --database) never depend on files in your charts folder.
    std::optional<std::filesystem::path> chartsDir;
    if (path.isEmpty()) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dir);
        QDir().mkpath(dir + "/charts");
        path = dir + "/poker_advisor.sqlite";
        chartsDir = std::filesystem::path((dir + "/charts").toStdString());
    }
    try {
        auto data = loadAdviceData(readResource, chartsDir);
        for (const auto& e : data->errors) dataErrors_.append(q(e));
        model_ = std::make_unique<AppModel>(storage::Database::open(path.toStdString()), data, [this] {
            // Worker thread: hand the result to the UI thread.
            QMetaObject::invokeMethod(
                this,
                [this] {
                    if (model_ && model_->deliverResults()) refresh();
                },
                Qt::QueuedConnection);
        });
        if (const auto offer = model_->findUnfinishedHand()) {
            resumeOffer_ = QVariantMap{
                {"handId", QVariant::fromValue<qint64>(offer->handId)},
                {"handNumber", offer->handNumber},
                {"eventCount", static_cast<int>(offer->eventCount)},
                {"startedAt", QDateTime::fromSecsSinceEpoch(offer->sessionStartedAt).toString("d MMM yyyy, HH:mm")}};
            emit resumeOfferChanged();
        }
    } catch (const std::exception& e) {
        startupError_ = QString("Could not open the database %1: %2").arg(path, q(e.what()));
    }
    emit readyChanged();
    refresh();
}

void HandController::resume() {
    if (!model_ || resumeOffer_.isEmpty()) return;
    const auto id = resumeOffer_.value("handId").toLongLong();
    resumeOffer_.clear();
    emit resumeOfferChanged();
    run([&] { model_->resume(id); });
}

void HandController::declineResume() {
    resumeOffer_.clear();
    emit resumeOfferChanged();
}

QString HandController::startTable(const QVariantMap& setup) {
    if (!model_) return "The app is not ready.";
    TableState table;
    const int players = setup.value("players", 6).toInt();
    if (players < kMinSeats || players > kMaxSeats) return "Players must be 2 to 9.";
    table.config.seatCount = players;
    table.config.stakes.smallBlind = setup.value("smallBlind", 1).toLongLong();
    table.config.stakes.bigBlind = setup.value("bigBlind", 2).toLongLong();
    table.config.stakes.ante = setup.value("ante", 0).toLongLong();
    table.config.heroSeat = setup.value("heroSeat", 1).toInt() - 1;
    table.button = setup.value("button", 1).toInt() - 1;
    const Chips stack = setup.value("stack", 200).toLongLong();
    const QStringList names = setup.value("names").toStringList();
    for (int i = 0; i < players; ++i) {
        QString name = i < names.size() ? names[i].trimmed() : QString();
        if (i == table.config.heroSeat) name = "You";
        if (name.isEmpty()) name = QString("Seat %1").arg(i + 1);
        table.seats[static_cast<std::size_t>(i)] = {name.toStdString(), stack, SeatStatus::Active, false};
    }
    if (table.config.heroSeat < 0 || table.config.heroSeat >= players) return "Your seat must be 1 to " + QString::number(players) + ".";
    if (table.button < 0 || table.button >= players) return "The button must be on seat 1 to " + QString::number(players) + ".";
    std::optional<std::string> error;
    run([&] { error = model_->startTable(table, QDateTime::currentSecsSinceEpoch()); });
    if (error) {
        QString text = q(*error);
        if (!text.isEmpty()) text[0] = text[0].toUpper();
        return text + ".";
    }
    return {};
}

template <class F>
void HandController::run(F&& f) {
    if (!model_) return;
    f();
    refresh();
}

void HandController::refresh() {
    screen_ = model_ ? toVariant(model_->view()) : toVariant(ScreenView{});
    emit screenChanged();
}

bool HandController::handleKey(int key, const QString& text, int modifiers) {
    if (!model_) return false;
    KeyPress press;
    const bool command = (modifiers & (Qt::ControlModifier | Qt::MetaModifier)) != 0;
    if (command) {
        if (key == Qt::Key_Z) press.kind = KeyPress::Kind::Undo;
        else if (key == Qt::Key_K) press.kind = KeyPress::Kind::Palette;
        else return false;
    } else {
        switch (key) {
            case Qt::Key_Delete: press.kind = KeyPress::Kind::Delete; break;
            case Qt::Key_Return:
            case Qt::Key_Enter: press.kind = KeyPress::Kind::Enter; break;
            case Qt::Key_Escape: press.kind = KeyPress::Kind::Escape; break;
            case Qt::Key_Backspace: press.kind = KeyPress::Kind::Backspace; break;
            case Qt::Key_Left: press.kind = KeyPress::Kind::Left; break;
            case Qt::Key_Right: press.kind = KeyPress::Kind::Right; break;
            case Qt::Key_Up: press.kind = KeyPress::Kind::Up; break;
            case Qt::Key_Down: press.kind = KeyPress::Kind::Down; break;
            case Qt::Key_Home: press.kind = KeyPress::Kind::Home; break;
            case Qt::Key_End: press.kind = KeyPress::Kind::End; break;
            default: {
                if (text.size() != 1 || text[0].unicode() > 127 || !text[0].isPrint()) return false;
                press.kind = KeyPress::Kind::Text;
                press.ch = static_cast<char>(text[0].unicode());
            }
        }
    }
    bool used = false;
    run([&] { used = model_->press(press); });
    return used;
}

void HandController::pickRank(int rank) {
    if (rank >= 0 && rank < kRankCount) run([&] { model_->pickRank(static_cast<Rank>(rank)); });
}
void HandController::pickSuit(int suit) {
    if (suit >= 0 && suit < kSuitCount) run([&] { model_->pickSuit(static_cast<Suit>(suit)); });
}
void HandController::fold() { run([&] { model_->fold(); }); }
void HandController::checkOrCall() { run([&] { model_->checkOrCall(); }); }
void HandController::raise() { run([&] { model_->raise(); }); }
void HandController::selectChip(int index) { run([&] { model_->selectChip(index); }); }
void HandController::setAmountText(const QString& text) { run([&] { model_->setAmountText(text.toStdString()); }); }
void HandController::confirm() { run([&] { model_->confirm(); }); }
void HandController::escape() { run([&] { model_->escape(); }); }
void HandController::undo() { run([&] { model_->undo(); }); }
void HandController::selectSeat(int seat) { run([&] { model_->selectSeat(seat); }); }
QVariantList HandController::eventKinds() const {
    QVariantList out;
    for (const EventKind& k : poker::app::eventKinds()) out.append(QVariantMap{{"id", q(k.id)}, {"label", q(k.label)}});
    return out;
}

namespace {
std::optional<std::size_t> indexOrSelected(int index) {
    return index >= 0 ? std::optional<std::size_t>(static_cast<std::size_t>(index)) : std::nullopt;
}
}  // namespace

void HandController::selectStep(int index) { run([&] { model_->selectStep(index); }); }
void HandController::editStep(int index) { run([&] { model_->openEditor(EditOp::Replace, indexOrSelected(index)); }); }
void HandController::insertBefore(int index) { run([&] { model_->openEditor(EditOp::Insert, indexOrSelected(index)); }); }
void HandController::deleteStep(int index) { run([&] { model_->openEditor(EditOp::Erase, indexOrSelected(index)); }); }
void HandController::openTool(const QString& kind) {
    run([&] { model_->openEditor(EditOp::Append, std::nullopt, kind.toStdString()); });
}
void HandController::openPalette() { run([&] { model_->openPalette(); }); }
void HandController::waitForAdvice(int milliseconds) {
    run([&] { model_->waitForAdvice(std::chrono::milliseconds(milliseconds)); });
}
void HandController::openReview() { run([&] { model_->openReview(); }); }
void HandController::closeReview() { run([&] { model_->closeReview(); }); }
void HandController::reviewOpenHand(int row) { run([&] { model_->reviewOpenHand(row); }); }
void HandController::reviewSelectDecision(int index) { run([&] { model_->reviewSelectDecision(index); }); }
void HandController::reviewStep(int delta) { run([&] { model_->reviewStep(delta); }); }
void HandController::reviewSetDifferedOnly(bool only) { run([&] { model_->reviewSetDifferedOnly(only); }); }
void HandController::reviewRecomputeOutdated() { run([&] { model_->reviewRecomputeOutdated(); }); }
QString HandController::addNote(const QString& text) {
    if (!model_) return "The app is not ready.";
    std::optional<std::string> error;
    run([&] { error = model_->addNote(text.toStdString()); });
    return error ? q(*error) : QString();
}
void HandController::deleteNote(qint64 noteId) { run([&] { model_->deleteNote(noteId); }); }
void HandController::openEndSession() {
    run([&] { model_->openPalette("end " + std::to_string(model_->view().profit.trackedStack)); });
}
void HandController::tick() { run([] {}); }
void HandController::openPlayerCommand(const QString& command) {
    run([&] {
        const std::string name = model_->view().stats.playerName;
        const std::string c = command.toStdString();
        model_->openPalette(c == "rename" ? "rename " + name + " to " : c == "merge" ? "merge " + name + " into " : "reset " + name);
    });
}
void HandController::setDraftField(const QString& key, const QString& value) {
    run([&] { model_->setDraftField(key.toStdString(), value.toStdString()); });
}
void HandController::setCommand(const QString& text) { run([&] { model_->setCommand(text.toStdString()); }); }
void HandController::applyEdit() { run([&] { model_->applyEdit(); }); }
void HandController::closeEditor() { run([&] { model_->closeEditor(); }); }

