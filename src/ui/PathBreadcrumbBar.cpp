#include "ui/PathBreadcrumbBar.h"

#include "ui/IconCache.h"

#include <QCoreApplication>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStyle>
#include <QToolButton>
#include <algorithm>

namespace xsync {

namespace {

constexpr size_t kMaxPooledSegments = 16;

QString escapeMnemonic(const QString& text) {
    QString out = text;
    out.replace(QLatin1Char('&'), QStringLiteral("&&"));
    return out;
}

class BreadcrumbSeparator final : public QLabel {
public:
    explicit BreadcrumbSeparator(QWidget* parent = nullptr) : QLabel(parent) {
        setObjectName(QStringLiteral("pathSep"));
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QPen pen(palette().color(QPalette::WindowText), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        const qreal cx = width() * 0.5;
        const qreal cy = height() * 0.5;
        QPainterPath path;
        path.moveTo(cx - 1.8, cy - 3.2);
        path.lineTo(cx + 1.6, cy);
        path.lineTo(cx - 1.8, cy + 3.2);
        p.drawPath(path);
    }
};

}  // namespace

PathBreadcrumbBar::PathBreadcrumbBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("pathBar"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(28);

    breadcrumbFrame_ = new QFrame(this);
    breadcrumbFrame_->setObjectName(QStringLiteral("pathBreadcrumbFrame"));
    breadcrumbFrame_->setMouseTracking(true);
    breadcrumbFrame_->installEventFilter(this);

    placeholderLabel_ = new QLabel(breadcrumbFrame_);
    placeholderLabel_->setObjectName(QStringLiteral("pathPlaceholder"));
    placeholderLabel_->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    placeholderLabel_->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    overflowBtn_ = new QToolButton(breadcrumbFrame_);
    overflowBtn_->setObjectName(QStringLiteral("pathOverflowBtn"));
    overflowBtn_->setText(QStringLiteral("\u2026"));
    overflowBtn_->setToolTip(QCoreApplication::translate("xsync", "Show parent directories"));
    overflowBtn_->setCursor(Qt::PointingHandCursor);
    overflowBtn_->setFocusPolicy(Qt::NoFocus);
    overflowBtn_->setVisible(false);

    overflowMenu_ = new QMenu(overflowBtn_);
    connect(overflowMenu_, &QMenu::aboutToHide, this, [this]() {
        overflowBtn_->setDown(false);
    });
    connect(overflowBtn_, &QToolButton::clicked, this, [this]() {
        emit activated();
        populateOverflowMenu();
        if (!overflowMenu_->isEmpty()) {
            overflowBtn_->setDown(true);
            overflowMenu_->popup(overflowBtn_->mapToGlobal(QPoint(0, overflowBtn_->height() + 2)));
        }
    });

    edit_ = new QLineEdit(this);
    edit_->setObjectName(QStringLiteral("pathLineEdit"));
    edit_->setVisible(false);
    edit_->installEventFilter(this);
    connect(edit_, &QLineEdit::returnPressed, this, &PathBreadcrumbBar::commitEdit);
}

std::vector<PathSegment> PathBreadcrumbBar::parseSegments(const QString& path) {
    std::vector<PathSegment> out;
    QString p = path.trimmed();
    if (p.isEmpty()) return out;

    p.replace(QLatin1Char('\\'), QLatin1Char('/'));

    // 1. Windows UNC path: //server/share[/dir1/dir2...]
    if (p.startsWith(QLatin1String("//")) && p.size() > 2 && p[2] != QLatin1Char('/')) {
        const QStringList parts = p.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.isEmpty()) {
            out.push_back({QStringLiteral("/"), QStringLiteral("/")});
            return out;
        }
        if (parts.size() == 1) {
            const QString root = QStringLiteral("//") + parts[0];
            out.push_back({root, root});
            return out;
        }
        QString accum = QStringLiteral("//") + parts[0] + QLatin1Char('/') + parts[1];
        out.push_back({accum, accum});
        for (int i = 2; i < parts.size(); ++i) {
            accum += QLatin1Char('/') + parts[i];
            out.push_back({parts[i], accum});
        }
        return out;
    }

    // 2. Windows drive path: C:/Users/Alice/Projects
    if (p.size() >= 2 && p[0].isLetter() && p[1] == QLatin1Char(':')) {
        const QString drive = p.left(2);
        QString accum = drive + QLatin1Char('/');
        out.push_back({drive, accum});
        const QStringList parts = p.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (const QString& part : parts) {
            if (!accum.endsWith(QLatin1Char('/'))) {
                accum += QLatin1Char('/');
            }
            accum += part;
            out.push_back({part, accum});
        }
        return out;
    }

    // 3. POSIX / Remote path: /home/user/projects
    if (p.startsWith(QLatin1Char('/'))) {
        out.push_back({QStringLiteral("/"), QStringLiteral("/")});
        const QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString accum;
        for (const QString& part : parts) {
            accum += QLatin1Char('/') + part;
            out.push_back({part, accum});
        }
        return out;
    }

    // 4. Relative path fallback
    const QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString accum;
    for (const QString& part : parts) {
        if (!accum.isEmpty()) accum += QLatin1Char('/');
        accum += part;
        out.push_back({part, accum});
    }
    return out;
}

void PathBreadcrumbBar::setPath(const QString& path) {
    const bool changed = (path_ != path);
    path_ = path;
    edit_->setText(path_);
    if (editing_) {
        exitEditMode(false);
    }
    if (changed) {
        segments_ = parseSegments(path_);
        rebuildSegmentWidgets();
    }
    relayoutBreadcrumbs();
}

QString PathBreadcrumbBar::placeholderText() const {
    return edit_->placeholderText();
}

void PathBreadcrumbBar::setPlaceholderText(const QString& text) {
    edit_->setPlaceholderText(text);
    placeholderLabel_->setText(text);
}

void PathBreadcrumbBar::enterEditMode() {
    if (editing_) {
        edit_->setFocus(Qt::OtherFocusReason);
        edit_->selectAll();
        return;
    }
    editing_ = true;
    edit_->setText(path_);
    breadcrumbFrame_->setVisible(false);
    edit_->setVisible(true);
    edit_->setFocus(Qt::OtherFocusReason);
    edit_->selectAll();
    emit activated();
}

void PathBreadcrumbBar::exitEditMode(bool restoreText) {
    if (restoreText) {
        edit_->setText(path_);
    }
    if (!editing_) return;
    editing_ = false;
    edit_->setVisible(false);
    breadcrumbFrame_->setVisible(true);
    relayoutBreadcrumbs();
}

bool PathBreadcrumbBar::isOverflowVisible() const {
    return overflowBtn_ && overflowBtn_->isVisible();
}

QSize PathBreadcrumbBar::sizeHint() const {
    return QSize(std::max(180, edit_->sizeHint().width()), 28);
}

QSize PathBreadcrumbBar::minimumSizeHint() const {
    return QSize(80, 28);
}

void PathBreadcrumbBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    breadcrumbFrame_->setGeometry(rect());
    edit_->setGeometry(rect());
    relayoutBreadcrumbs();
}

void PathBreadcrumbBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    breadcrumbFrame_->setGeometry(rect());
    edit_->setGeometry(rect());
    relayoutBreadcrumbs();
}

void PathBreadcrumbBar::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange ||
        event->type() == QEvent::ApplicationFontChange) {
        relayoutBreadcrumbs();
    }
}

bool PathBreadcrumbBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == breadcrumbFrame_) {
        if (event->type() == QEvent::MouseMove) {
            const auto* me = static_cast<QMouseEvent*>(event);
            const bool inEditZone = segments_.empty() || me->position().toPoint().x() > lastVisibleRight_;
            breadcrumbFrame_->setCursor(inEditZone ? Qt::IBeamCursor : Qt::ArrowCursor);
        } else if (event->type() == QEvent::MouseButtonPress) {
            const auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton) {
                const bool inEditZone = segments_.empty() || me->position().toPoint().x() > lastVisibleRight_;
                if (inEditZone) {
                    enterEditMode();
                    return true;
                }
            }
        } else if (event->type() == QEvent::ContextMenu) {
            const auto* ce = static_cast<QContextMenuEvent*>(event);
            showBarContextMenu(ce->globalPos(), -1);
            return true;
        }
    } else if (watched == edit_) {
        if (event->type() == QEvent::KeyPress) {
            const auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Escape) {
                exitEditMode(true);
                emit editCanceled();
                return true;
            }
        } else if (event->type() == QEvent::FocusIn) {
            emit activated();
        } else if (event->type() == QEvent::FocusOut) {
            const auto* fe = static_cast<QFocusEvent*>(event);
            if (editing_ && fe->reason() != Qt::PopupFocusReason &&
                fe->reason() != Qt::ActiveWindowFocusReason) {
                exitEditMode(true);
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PathBreadcrumbBar::rebuildSegmentWidgets() {
    const size_t n = segments_.size();

    while (segmentButtons_.size() < n) {
        const size_t idx = segmentButtons_.size();
        auto* btn = new QToolButton(breadcrumbFrame_);
        btn->setObjectName(QStringLiteral("pathSegmentBtn"));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setContextMenuPolicy(Qt::CustomContextMenu);
        btn->setVisible(false);

        connect(btn, &QToolButton::clicked, this, [this, idx]() {
            if (idx < segments_.size()) {
                const QString target = segments_[idx].fullPath;
                emit activated();
                emit pathActivated(target);
            }
        });
        connect(btn, &QWidget::customContextMenuRequested, this, [this, btn, idx](const QPoint& pos) {
            if (idx < segments_.size()) {
                showBarContextMenu(btn->mapToGlobal(pos), static_cast<int>(idx));
            }
        });

        segmentButtons_.push_back(btn);
    }

    // Defer deletion of excess pooled buttons beyond kMaxPooledSegments to prevent UAF inside clicked()
    while (segmentButtons_.size() > std::max(n, kMaxPooledSegments)) {
        QToolButton* excess = segmentButtons_.back();
        segmentButtons_.pop_back();
        excess->hide();
        excess->deleteLater();
    }

    const size_t neededSeps = (n > 1) ? (n - 1) : 0;
    while (separators_.size() < neededSeps) {
        auto* sep = new BreadcrumbSeparator(breadcrumbFrame_);
        sep->setVisible(false);
        separators_.push_back(sep);
    }
    while (separators_.size() > std::max(neededSeps, kMaxPooledSegments)) {
        QWidget* excess = separators_.back();
        separators_.pop_back();
        excess->hide();
        excess->deleteLater();
    }

    for (size_t i = 0; i < n; ++i) {
        QToolButton* btn = segmentButtons_[i];
        btn->setText(escapeMnemonic(segments_[i].label));
        btn->setToolTip(segments_[i].fullPath);
        const bool isCurrent = (i + 1 == n);
        if (btn->property("current").toBool() != isCurrent) {
            btn->setProperty("current", isCurrent);
            if (QStyle* st = btn->style()) {
                st->unpolish(btn);
                st->polish(btn);
            }
        }
    }
    for (size_t i = n; i < segmentButtons_.size(); ++i) {
        segmentButtons_[i]->setVisible(false);
    }
}

void PathBreadcrumbBar::relayoutBreadcrumbs() {
    if (!breadcrumbFrame_) return;
    const QRect inner = breadcrumbFrame_->contentsRect();
    if (inner.width() <= 0 || inner.height() <= 0) return;

    constexpr int kPadX = 3;
    constexpr int kSepW = 8;
    constexpr int kSepH = 10;
    constexpr int kBtnMinW = 20;
    constexpr int kSegChromeW = 14;  // 2px border + 10px horizontal padding + 2px safety margin

    const int btnH = std::min(22, inner.height());
    const int btnY = inner.y() + (inner.height() - btnH) / 2;
    const int sepY = inner.y() + (inner.height() - kSepH) / 2;
    const int innerLeft = inner.x() + kPadX;
    const int innerRight = inner.x() + inner.width() - kPadX;
    const int fullAvailW = std::max(0, innerRight - innerLeft);

    for (QWidget* sep : separators_) {
        sep->setVisible(false);
    }

    if (segments_.empty()) {
        overflowBtn_->setVisible(false);
        for (QToolButton* btn : segmentButtons_) {
            btn->setVisible(false);
        }
        firstVisible_ = 0;
        lastVisibleRight_ = innerLeft;
        placeholderLabel_->setGeometry(innerLeft, btnY, fullAvailW, btnH);
        placeholderLabel_->setVisible(true);
        return;
    }

    placeholderLabel_->setVisible(false);

    const int n = static_cast<int>(segments_.size());
    std::vector<int> segW(static_cast<size_t>(n), kBtnMinW);
    for (int i = 0; i < n; ++i) {
        QToolButton* btn = segmentButtons_[static_cast<size_t>(i)];
        const QString fullEsc = escapeMnemonic(segments_[static_cast<size_t>(i)].label);
        if (btn->text() != fullEsc) {
            btn->setText(fullEsc);
        }
        btn->ensurePolished();
        QFont f = btn->font();
        if (i == n - 1) {
            f.setWeight(QFont::DemiBold);
        }
        const QFontMetrics fm(f);
        const int fmW = fm.horizontalAdvance(segments_[static_cast<size_t>(i)].label) + kSegChromeW;
        segW[static_cast<size_t>(i)] = std::max(kBtnMinW, fmW);
    }

    overflowBtn_->ensurePolished();
    const int overflowW = std::max(
        22, overflowBtn_->fontMetrics().horizontalAdvance(QStringLiteral("\u2026")) + kSegChromeW);

    const int trailingReserve = (fullAvailW >= 120) ? 20 : 0;
    const int budgetW = std::max(0, fullAvailW - trailingReserve);

    int totalAllW = 0;
    for (int i = 0; i < n; ++i) {
        totalAllW += segW[static_cast<size_t>(i)];
    }
    if (n > 1) {
        totalAllW += (n - 1) * kSepW;
    }

    bool showOverflow = false;
    int firstVis = 0;
    if (totalAllW <= budgetW || n == 1) {
        showOverflow = false;
        firstVis = 0;
    } else {
        showOverflow = true;
        firstVis = n - 1;
        int usedW = overflowW + kSepW + segW[static_cast<size_t>(n - 1)];
        for (int i = n - 2; i >= 1; --i) {
            const int candidate = usedW + kSepW + segW[static_cast<size_t>(i)];
            if (candidate <= budgetW) {
                usedW = candidate;
                firstVis = i;
            } else {
                break;
            }
        }
        // Avoid replacing a single short root segment (like "/") with an equally wide "…" button
        if (firstVis == 1 && segW[0] <= overflowW) {
            showOverflow = false;
            firstVis = 0;
        }
    }
    firstVisible_ = firstVis;

    for (int i = 0; i < firstVis; ++i) {
        segmentButtons_[static_cast<size_t>(i)]->setVisible(false);
    }

    int x = innerLeft;
    size_t sepIdx = 0;
    if (showOverflow) {
        overflowBtn_->setGeometry(x, btnY, overflowW, btnH);
        overflowBtn_->setVisible(true);
        x += overflowW;
        if (sepIdx < separators_.size()) {
            separators_[sepIdx]->setGeometry(x, sepY, kSepW, kSepH);
            separators_[sepIdx]->setVisible(true);
            ++sepIdx;
        }
        x += kSepW;
    } else {
        overflowBtn_->setVisible(false);
    }

    for (int i = firstVis; i < n; ++i) {
        if (i > firstVis) {
            if (x + kSepW > innerRight) {
                segmentButtons_[static_cast<size_t>(i)]->setVisible(false);
                continue;
            }
            if (sepIdx < separators_.size()) {
                separators_[sepIdx]->setGeometry(x, sepY, kSepW, kSepH);
                separators_[sepIdx]->setVisible(true);
                ++sepIdx;
            }
            x += kSepW;
        }

        QToolButton* btn = segmentButtons_[static_cast<size_t>(i)];
        int w = segW[static_cast<size_t>(i)];
        const int limitRight = (i == n - 1 && fullAvailW >= 120 && (innerRight - x - trailingReserve) >= 48)
                                   ? (innerRight - trailingReserve)
                                   : innerRight;
        const int maxW = std::max(0, limitRight - x);
        if (maxW <= 0) {
            btn->setVisible(false);
            continue;
        }
        if (w > maxW) {
            QFont f = btn->font();
            if (i == n - 1) {
                f.setWeight(QFont::DemiBold);
            }
            const QFontMetrics fm(f);
            const int maxTextW = std::max(0, maxW - kSegChromeW);
            const QString elided =
                fm.elidedText(segments_[static_cast<size_t>(i)].label, Qt::ElideRight, maxTextW);
            btn->setText(escapeMnemonic(elided));
            w = maxW;
        }
        btn->setGeometry(x, btnY, w, btnH);
        btn->setVisible(true);
        x += w;
    }

    lastVisibleRight_ = x;
}

void PathBreadcrumbBar::populateOverflowMenu() {
    if (!overflowMenu_) return;
    overflowMenu_->clear();
    const int limit = std::min(firstVisible_, static_cast<int>(segments_.size()));
    for (int i = 0; i < limit; ++i) {
        const PathSegment& seg = segments_[static_cast<size_t>(i)];
        QAction* act = overflowMenu_->addAction(IconCache::folderIcon(), escapeMnemonic(seg.label));
        act->setToolTip(seg.fullPath);
        connect(act, &QAction::triggered, this, [this, target = seg.fullPath]() {
            emit activated();
            emit pathActivated(target);
        });
    }
}

void PathBreadcrumbBar::showBarContextMenu(const QPoint& globalPos, int segmentIndex) {
    emit activated();
    QMenu menu(this);
    if (segmentIndex >= 0 && segmentIndex < static_cast<int>(segments_.size())) {
        const PathSegment& seg = segments_[static_cast<size_t>(segmentIndex)];
        QAction* actOpen = menu.addAction(QCoreApplication::translate("xsync", "Open \"%1\"").arg(escapeMnemonic(seg.label)));
        connect(actOpen, &QAction::triggered, this, [this, target = seg.fullPath]() {
            emit pathActivated(target);
        });
        QAction* actCopy = menu.addAction(QCoreApplication::translate("xsync", "Copy Path"));
        connect(actCopy, &QAction::triggered, this, [target = seg.fullPath]() {
            QApplication::clipboard()->setText(target);
        });
        menu.addSeparator();
    } else if (!path_.isEmpty()) {
        QAction* actCopy = menu.addAction(QCoreApplication::translate("xsync", "Copy Path"));
        connect(actCopy, &QAction::triggered, this, [target = path_]() {
            QApplication::clipboard()->setText(target);
        });
        menu.addSeparator();
    }
    QAction* actEdit = menu.addAction(QCoreApplication::translate("xsync", "Edit Path\tCtrl+L"));
    connect(actEdit, &QAction::triggered, this, &PathBreadcrumbBar::enterEditMode);
    menu.exec(globalPos);
}

void PathBreadcrumbBar::commitEdit() {
    const QString text = edit_->text().trimmed();
    exitEditMode(true);
    if (!text.isEmpty()) {
        emit pathSubmitted(text);
    }
}

}  // namespace xsync
