#pragma once
#include <QtWidgets>
#include <functional>
#include "widgets.h"
#include "library.h"

// Old page fades and drifts away over the new one.
class PageFade : public QWidget
{
public:
    static void run(QWidget* host, const std::function<void()>& change)
    {
        if (!host->isVisible()) { change(); return; }
        const QPixmap old = host->grab();
        change();
        new PageFade(host, old);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setOpacity(m_t.value());
        p.drawPixmap(0, int((1.0 - m_t.value()) * 14), m_old);
    }

private:
    PageFade(QWidget* host, const QPixmap& old) : QWidget(host), m_old(old)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(host->rect());
        m_t.set(1.0);
        connect(&m_t, &Tween::changed, this, [this] { update(); if (m_t.value() <= 0.001) deleteLater(); });
        show();
        raise();
        m_t.to(0.0, 220);
    }
    QPixmap m_old;
    Tween m_t{this};
};

// The playlist's big header; folds away smoothly when the list is scrolled.
class CollapsingBox : public QWidget
{
public:
    explicit CollapsingBox(QWidget* inner) : m_inner(inner)
    {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->addWidget(inner);
        connect(&m_t, &Tween::changed, this, [this] {
            setMaximumHeight(m_t.value() >= 0.999 ? QWIDGETSIZE_MAX : int(fullHeight() * m_t.value()));
        });
        m_t.set(1.0);
    }
    int fullHeight() const { return m_inner->sizeHint().height(); }
    bool folded() const { return m_t.target() < 0.5; }
    void setFolded(bool f) { if (f != folded()) m_t.to(f ? 0.0 : 1.0, 200); }

private:
    QWidget* m_inner;
    Tween m_t{this};
};

// "# Title Album Date added (clock)" above a playlist, lined up with the rows.
class ColumnHeader : public QWidget
{
public:
    explicit ColumnHeader(QListView* view) : m_view(view) { setFixedHeight(32); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        const QRectF r = QRectF(0, 0, m_view->viewport()->width(), height()).adjusted(10, 0, -10, 0);
        const TableCols c(r);
        const int align = Qt::AlignLeft | Qt::AlignVCenter;
        p.setFont(Theme::font(13));
        p.setPen(Theme::subtext());
        p.drawText(QRectF(r.left(), 0, 60, height()), Qt::AlignCenter, QStringLiteral("#"));
        p.drawText(QRectF(r.left() + 62, 0, 120, height()), align, QStringLiteral("Title"));
        if (c.album) p.drawText(QRectF(c.albumX, 0, 120, height()), align, QStringLiteral("Album"));
        if (c.added) p.drawText(QRectF(c.addedX, 0, 120, height()), align, QStringLiteral("Date added"));
        const QPointF clock(c.durR - 8, height() / 2.0);
        p.drawEllipse(clock, 6.5, 6.5);
        p.drawLine(clock, clock + QPointF(0, -4));
        p.drawLine(clock, clock + QPointF(3, 0));
        p.fillRect(QRectF(r.left(), height() - 1, r.width(), 1), Theme::fgA(30));
    }

private:
    QListView* m_view;
};

class QueueButton : public QAbstractButton
{
public:
    QueueButton()
    {
        setFixedSize(36, 36);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(QStringLiteral("Queue"));
        bindUpdate(this, { &m_hover, &m_active });
    }
    void setActive(bool a) { m_active.to(a ? 1.0 : 0.0, 220); }

protected:
    void enterEvent(QEnterEvent*) override { m_hover.to(1.0, 160); }
    void leaveEvent(QEvent*) override      { m_hover.to(0.0, 260); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor c = Theme::mix(Theme::mix(Theme::subtext(), Theme::fg(), m_hover.value()),
                                    Theme::accent(), m_active.value());
        p.setPen(QPen(c, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawRoundedRect(QRectF(10, 9, 16, 7), 2, 2);
        p.drawLine(10, 21, 26, 21);
        p.drawLine(10, 26, 26, 26);
    }

private:
    Tween m_hover{this}, m_active{this};
};

// Right-hand queue: now playing, queued songs, then the rest of the playlist.
// Double-click plays, drag re-orders, right-click removes.
class QueuePanel : public TintWidget
{
public:
    static constexpr int kWidth = 320;
    struct Row { int id; QString title, artist; };
    std::function<void(bool queued, int index)> onJump;
    std::function<void(const QVector<int>& queued, const QVector<int>& rest)> onEdit;

    QueuePanel() : TintWidget(0.0, 0, 12)
    {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(6, 10, 6, 6);
        m_list = new QListWidget;
        m_list->setFrameShape(QFrame::NoFrame);
        m_list->setDragDropMode(QAbstractItemView::InternalMove);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setContextMenuPolicy(Qt::CustomContextMenu);
        v->addWidget(m_list);

        connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
            const int sec = it->data(kSection).toInt();
            if (sec == Queued || sec == Rest) {
                const int at = indexIn(it);
                QTimer::singleShot(0, this, [this, sec, at] { if (onJump) onJump(sec == Queued, at); });
            }
        });
        connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint& pt) {
            QListWidgetItem* it = m_list->itemAt(pt);
            if (!it || it->data(kSection).toInt() < Queued) return;
            QMenu menu(this);
            QAction* rm = menu.addAction(QStringLiteral("Remove from queue"));
            if (menu.exec(m_list->viewport()->mapToGlobal(pt)) != rm) return;
            delete it;
            emitOrder();
        });
        connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this] {
            QTimer::singleShot(0, this, [this] { emitOrder(); });
        });
    }

    void show(const QVector<Row>& now, const QVector<Row>& queued, const QVector<Row>& rest, const QString& from)
    {
        sty(m_list, QStringLiteral("QListWidget{background:transparent;color:%1;font-size:13px;outline:none;}"
                                   "QListWidget::item{padding:6px 10px;border-radius:6px;}"
                                   "QListWidget::item:hover,QListWidget::item:selected{background:rgba(127,127,127,0.25);}")
                        .arg(Theme::fg().name()));
        m_list->clear();
        section(QStringLiteral("Now playing"), now, Now);
        if (!queued.isEmpty()) section(QStringLiteral("Next in queue"), queued, Queued);
        if (!rest.isEmpty())   section(QStringLiteral("Next from: ") + from, rest, Rest);
    }

private:
    enum Section { Header, Now, Queued, Rest };
    static constexpr int kSection = Qt::UserRole, kId = Qt::UserRole + 1;

    void section(const QString& title, const QVector<Row>& rows, Section s)
    {
        auto* h = new QListWidgetItem(title, m_list);
        h->setData(kSection, Header);
        h->setData(kId, int(s));
        h->setFlags(Qt::ItemIsEnabled | Qt::ItemIsDropEnabled);
        QFont f = Theme::font(14, QFont::Bold);
        h->setFont(f);
        for (const Row& r : rows) {
            auto* it = new QListWidgetItem(r.title + QLatin1Char('\n') + r.artist, m_list);
            it->setData(kSection, int(s));
            it->setData(kId, r.id);
            Qt::ItemFlags fl = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
            if (s >= Queued) fl |= Qt::ItemIsDragEnabled;
            it->setFlags(fl);
            if (s == Now) it->setForeground(Theme::accent());
        }
    }
    int indexIn(QListWidgetItem* item) const
    {
        int n = 0;
        for (int i = m_list->row(item) - 1; i >= 0; --i, ++n)
            if (m_list->item(i)->data(kSection).toInt() == Header) break;
        return n;
    }
    // A row belongs to whichever heading it now sits under.
    void emitOrder()
    {
        QVector<int> q, rest;
        int under = Now;
        for (int i = 0; i < m_list->count(); ++i) {
            const QListWidgetItem* it = m_list->item(i);
            const int sec = it->data(kSection).toInt();
            if (sec == Header) under = it->data(kId).toInt();
            else if (sec != Now) (under == Rest ? rest : q).push_back(it->data(kId).toInt());
        }
        if (onEdit) onEdit(q, rest);
    }
    QListWidget* m_list;
};

// Settings and themes as a page of the main window.
class SettingsPage : public TintWidget
{
public:
    std::function<void()> onBack;
    std::function<QWidget*()> makeGeneral, makeThemes;
    std::function<void(QWidget*)> keepThemes;

    SettingsPage() : TintWidget(0.5, 300, 12)
    {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(24, 18, 14, 14);
        auto* bar = new QHBoxLayout;
        auto* back = button(QStringLiteral("\u2190 Back"));
        back->setCheckable(false);
        m_general = button(QStringLiteral("General"));
        m_themes = button(QStringLiteral("Themes"));
        bar->addWidget(back);
        bar->addSpacing(16);
        bar->addWidget(m_general);
        bar->addWidget(m_themes);
        bar->addStretch(1);
        v->addLayout(bar);
        m_body = new QStackedWidget;
        sty(m_body, QStringLiteral("QStackedWidget{background:transparent;}"
                                   "QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;}"
                                   "QPushButton{background:rgba(127,127,127,0.22);color:white;border:none;border-radius:14px;padding:6px 16px;}"
                                   "QPushButton:hover{background:rgba(127,127,127,0.38);}"
                                   "QLineEdit,QComboBox{background:rgba(127,127,127,0.18);color:white;border:1px solid transparent;border-radius:6px;padding:6px 8px;}"
                                   "QLineEdit:focus,QComboBox:focus{border-color:rgba(255,255,255,0.5);}"));
        v->addWidget(m_body, 1);
        connect(back, &QPushButton::clicked, this, [this] { if (onBack) onBack(); });
        connect(m_general, &QPushButton::clicked, this, [this] { open(0); });
        connect(m_themes, &QPushButton::clicked, this, [this] { open(1); });
    }

    void open(int tab)
    {
        m_general->setChecked(tab == 0);
        m_themes->setChecked(tab == 1);
        if (tab == 0) {
            leave();
            if (!m_gen) m_body->addWidget(m_gen = makeGeneral());
        } else if (!m_thm) {
            m_body->addWidget(m_thm = makeThemes());
        }
        QWidget* w = tab == 0 ? m_gen : m_thm;
        if (w != m_body->currentWidget()) PageFade::run(m_body, [this, w] { m_body->setCurrentWidget(w); });
    }
    // Leaving the themes tab keeps whatever is on screen.
    void leave()
    {
        if (!m_thm) return;
        QWidget* t = m_thm;
        dropThemes();
        if (keepThemes) keepThemes(t);
    }
    // Rebuilt next time, so it starts from the theme that is in use then.
    void dropThemes()
    {
        if (!m_thm) return;
        m_body->removeWidget(m_thm);
        m_thm->deleteLater();
        m_thm = nullptr;
    }

private:
    QPushButton* button(const QString& text)
    {
        auto* b = new QPushButton(text);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCheckable(true);
        sty(b, QStringLiteral("QPushButton{background:rgba(127,127,127,0.18);color:white;border:none;border-radius:16px;"
                              "padding:7px 18px;font-weight:700;}QPushButton:hover{background:rgba(127,127,127,0.30);}"
                              "QPushButton:checked{background:white;color:black;}"));
        return b;
    }
    QPushButton *m_general, *m_themes;
    QStackedWidget* m_body;
    QWidget *m_gen = nullptr, *m_thm = nullptr;
};
