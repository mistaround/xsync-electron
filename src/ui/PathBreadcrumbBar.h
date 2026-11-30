#pragma once

#include <QString>
#include <QWidget>
#include <vector>

class QFrame;
class QLabel;
class QLineEdit;
class QMenu;
class QToolButton;

namespace xsync {

struct PathSegment {
    QString label;
    QString fullPath;
};

// Dual-mode path bar:
// - Breadcrumb mode (default): displays each directory level as a clickable button
//   with an automatic left-side overflow dropdown ("…") for deep or narrow paths.
// - Edit mode: switches to an inline QLineEdit when clicking trailing empty space,
//   pressing Ctrl+L / Alt+D, or choosing "Edit Path" from the context menu.
class PathBreadcrumbBar : public QWidget {
    Q_OBJECT
public:
    explicit PathBreadcrumbBar(QWidget* parent = nullptr);

    static std::vector<PathSegment> parseSegments(const QString& path);

    QString path() const { return path_; }
    void setPath(const QString& path);

    QString placeholderText() const;
    void setPlaceholderText(const QString& text);

    bool isEditing() const { return editing_; }
    void enterEditMode();
    void exitEditMode(bool restoreText = true);

    QLineEdit* lineEdit() const { return edit_; }
    QMenu* overflowMenu() const { return overflowMenu_; }
    const std::vector<PathSegment>& segments() const { return segments_; }
    int firstVisibleSegmentIndex() const { return firstVisible_; }
    bool isOverflowVisible() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void pathActivated(const QString& path);
    void pathSubmitted(const QString& path);
    void editCanceled();
    void activated();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void rebuildSegmentWidgets();
    void relayoutBreadcrumbs();
    void populateOverflowMenu();
    void showBarContextMenu(const QPoint& globalPos, int segmentIndex);
    void commitEdit();

    QString path_;
    std::vector<PathSegment> segments_;
    bool editing_ = false;
    int firstVisible_ = 0;
    int lastVisibleRight_ = 0;

    QFrame* breadcrumbFrame_ = nullptr;
    QLabel* placeholderLabel_ = nullptr;
    QToolButton* overflowBtn_ = nullptr;
    QMenu* overflowMenu_ = nullptr;
    std::vector<QToolButton*> segmentButtons_;
    std::vector<QWidget*> separators_;

    QLineEdit* edit_ = nullptr;
};

}  // namespace xsync
