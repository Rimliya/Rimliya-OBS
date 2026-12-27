// SPDX-License-Identifier: GPL-2.0-only
// Adapted from the pinned Kaibo area_picker.cpp. See docs/NOTICES.md.
#include "ui/area_picker.hpp"
#include "app/i18n.hpp"
#include "app/qt_compat.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

#include <QApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

namespace kaibo::ui {
namespace {
constexpr int kAreaRole = Qt::UserRole + 1;
constexpr int kCurrentRole = Qt::UserRole + 2;

// OBS skins also style QListView::item (including inactive and disabled states).
// Keep Qt's selection/accessibility model, but paint each row with Studio tokens.
class AreaRows final : public QStyledItemDelegate {
	QListWidget *list;

public:
	explicit AreaRows(QListWidget *owner) : QStyledItemDelegate(owner), list(owner) {}

	QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
	{
		// Fit whole rows, even at a fractional screen scale or with wrapped history.
		const int available = list->viewport()->height();
		const int count = std::max(1, qRound(available / 32.0));
		return {100, std::clamp(available / count, 26, 38)};
	}

	void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
	{
		const auto &theme = Theme::instance();
		const bool header = !index.data(kAreaRole).isValid();
		const bool enabled = index.flags().testFlag(Qt::ItemIsSelectable);
		const bool selected = enabled && opt.state.testFlag(QStyle::State_Selected);
		const bool hover = enabled && opt.state.testFlag(QStyle::State_MouseOver);
		const bool current = index.data(kCurrentRole).toBool();
		const QColor fg = theme.color(selected || current ? "brand-ink" : header || !enabled ? "ink-muted" : "ink");
		const QRect r = opt.rect.adjusted(0, 1, -3, -1);
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		p->fillRect(opt.rect, theme.color("surface"));
		if (selected || hover) {
			p->setPen(Qt::NoPen);
			p->setBrush(theme.color(selected ? "brand-soft" : "surface-raised"));
			p->drawRoundedRect(r, 6, 6);
		}
		QFont font("Microsoft YaHei UI");
		font.setPixelSize(header ? 11 : 13);
		if (header || current || selected)
			font.setWeight(QFont::DemiBold);
		p->setFont(font);
		p->setPen(fg);
		const QRect label = r.adjusted(10, 0, current ? -33 : -10, 0);
		const auto text = p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, label.width());
		p->drawText(label, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
		if (header) {
			const int x = label.left() + p->fontMetrics().horizontalAdvance(text) + 10;
			p->setPen(theme.color("line"));
			if (x < label.right())
				p->drawLine(x, label.center().y(), label.right(), label.center().y());
		} else if (current) {
			const QPointF c(r.right() - 16, r.center().y());
			p->setPen(QPen(fg, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p->drawPolyline(QPolygonF{c + QPointF(-5, 0), c + QPointF(-1, 4), c + QPointF(6, -4)});
		}
		p->restore();
	}
};

// Use logical coordinates throughout. The active monitor can start left of zero,
// or have only a few rows of room between the editor and the taskbar.
QRect popupBounds(const QWidget *anchor, bool loadingOrFailed)
{
	const QRect button(anchor->mapToGlobal(QPoint()), anchor->size());
	const auto *screen = QGuiApplication::screenAt(button.center());
	if (!screen)
		screen = anchor->screen();
	const QRect work = screen->availableGeometry().adjusted(8, 8, -8, -8);
	const int width = std::min(std::clamp(button.width(), 284, 400), work.width());
	const int below = work.bottom() - button.bottom() - 5;
	const int above = button.top() - work.top() - 5;
	const int want = loadingOrFailed ? 188 : 420;
	const bool down = below >= want || below >= above;
	const int height = std::min({want, std::max(176, std::max(above, below)), work.height()});
	const int x = std::clamp(button.left(), work.left(), work.right() - width + 1);
	const int y = std::clamp(down ? button.bottom() + 6 : button.top() - 5 - height,
				 work.top(), work.bottom() - height + 1);
	return {x, y, width, height};
}

void revealCurrent(QListWidget *list)
{
	list->doItemsLayout();
	if (list->count() == 0)
		return;
	const int rows = std::max(1, list->viewport()->height() / std::max(1, list->sizeHintForRow(0)));
	const int current = list->currentRow();
	const int first = current < rows ? 0 : current - rows / 2;
	list->scrollToItem(list->item(first), QAbstractItemView::PositionAtTop);
}
}

AreaPicker::AreaPicker(QWidget *parent) : QFrame(parent)
{
	// Qt::Popup maps to a WS_POPUP window on Windows, and the system never routes
	// IME composition to those, so the search field silently refused CJK input.
	// A tool window is an ordinary top-level window and does get IME; the popup
	// behaviours (close on outside click, on Esc, on app deactivate) are restored
	// in open() and eventFilter().
	setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
	setObjectId(this, QStringLiteral("KbPopup"));
	setAttribute(Qt::WA_StyledBackground);

	auto *col = new QVBoxLayout(this);
	col->setSizeConstraint(QLayout::SetNoConstraint);
	col->setContentsMargins(8, 8, 8, 8);
	col->setSpacing(8);

	// QLineEdit::addAction places its icon against the line edit's own contents
	// rect, which ignores the QSS min-height, so the glyph sat well below the
	// text baseline. Lay the icon out ourselves so it centres on the field.
	auto *searchBox = new QFrame(this);
	setObjectId(searchBox, QStringLiteral("KbSearch"));
	// Fixed vertical policy: when the result list hides itself (no matches) the
	// layout redistributes the freed space, and a Preferred frame would be
	// stretched into a tall box, dragging the recent row out of place.
	searchBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	searchBox->setFixedHeight(38);
	auto *searchRow = new QHBoxLayout(searchBox);
	searchRow->setContentsMargins(10, 0, 8, 0);
	searchRow->setSpacing(6);
	m_searchIcon = new QLabel(searchBox);
	m_searchIcon->setFixedSize(16, 16);
	m_searchIcon->setPixmap(Theme::instance().pixmap(QStringLiteral("search"),
							 Theme::instance().color(QStringLiteral("ink-muted")), 16,
							 devicePixelRatioF()));
	m_searchIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
	searchRow->addWidget(m_searchIcon, 0, Qt::AlignVCenter);

	m_search = new QLineEdit(searchBox);
	m_search->setPlaceholderText(T("Area.Search"));
	m_search->setClearButtonEnabled(true);
	m_search->setFrame(false);
	m_search->setAccessibleName(T("Area.Search"));
	m_search->installEventFilter(this);
	searchRow->addWidget(m_search, 1);
	col->addWidget(searchBox);

	m_recentLabel = new QLabel(T("Area.Recent"), this);
	m_recentLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	col->addWidget(m_recentLabel);
	m_recentBox = new QWidget(this);
	m_recentBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	m_recentFlow = new FlowLayout(m_recentBox, 6);
	col->addWidget(m_recentBox);

	m_list = new QListWidget(this);
	m_list->setItemDelegate(new AreaRows(m_list));
	m_list->setUniformItemSizes(true);
	m_list->setMouseTracking(true);
	m_list->viewport()->setAttribute(Qt::WA_Hover);
	m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
	m_list->setAccessibleName(T("Room.Area"));
	m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
	col->addWidget(m_list, 1);

	m_empty = new QLabel(this);
	m_empty->setAlignment(Qt::AlignCenter);
	m_empty->setWordWrap(true);
	m_empty->setTextFormat(Qt::PlainText);
	m_empty->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
	col->addWidget(m_empty, 1);

	m_retry = new QPushButton(T("Loading.Retry"), this);
	m_retry->setProperty("kbSize", QStringLiteral("sm"));
	m_retry->setCursor(Qt::PointingHandCursor);
	connect(m_retry, &QPushButton::clicked, this, &AreaPicker::retryRequested);
	col->addWidget(m_retry, 0, Qt::AlignHCenter);

	connect(m_search, &QLineEdit::textChanged, this, &AreaPicker::rebuildList);
	const auto pickItem = [this](QListWidgetItem *item) {
		if (item && item->flags().testFlag(Qt::ItemIsSelectable))
			choose(item->data(kAreaRole).toInt());
	};
	connect(m_list, &QListWidget::itemActivated, this, pickItem);
	connect(m_list, &QListWidget::itemClicked, this, pickItem);
}

void AreaPicker::open(QWidget *anchor, const std::vector<AreaGroup> &groups, const std::vector<int> &recent,
		      int current, bool loading)
{
	m_anchor = anchor;
	setStyleSheet(Theme::instance().styleSheet());
	{
		const QSignalBlocker quiet(m_search);
		m_search->clear();
	}
	updateData(groups, recent, current, loading);
	if (QApplication *app = qobject_cast<QApplication *>(QCoreApplication::instance()))
		app->installEventFilter(this);
	show();
	raise();
	activateWindow();
	m_search->setFocus();
	// Windows finalizes the monitor's scale and frame geometry on first show.
	QTimer::singleShot(0, this, [this] {
		if (!isVisible() || !m_anchor)
			return;
		const auto bounds = popupBounds(m_anchor, m_groups.empty());
		setFixedSize(bounds.size());
		move(bounds.topLeft());
		layout()->activate();
		revealCurrent(m_list);
	});
}

void AreaPicker::updateData(const std::vector<AreaGroup> &groups, const std::vector<int> &recent, int current,
			    bool loading)
{
	m_groups = groups;
	m_recent = recent;
	m_current = current;
	m_loading = loading;
	if (m_anchor) {
		const auto bounds = popupBounds(m_anchor, m_groups.empty());
		setFixedSize(bounds.size());
		move(bounds.topLeft());
	}
	rebuildRecent();
	rebuildList();
}

bool AreaPicker::needsUpdate(const std::vector<AreaGroup> &groups, const std::vector<int> &recent, int current,
			     bool loading) const
{
	return loading != m_loading || current != m_current || recent != m_recent || groups.size() != m_groups.size() ||
	       groups.empty() != m_groups.empty();
}

void AreaPicker::refreshTheme()
{
	setStyleSheet(Theme::instance().styleSheet());
	m_searchIcon->setPixmap(Theme::instance().pixmap(QStringLiteral("search"),
							 Theme::instance().color(QStringLiteral("ink-muted")), 16,
							 devicePixelRatioF()));
	if (!isVisible())
		return;
	rebuildRecent();
	rebuildList();
	update();
}

void AreaPicker::rebuildRecent()
{
	while (QLayoutItem *item = m_recentFlow->takeAt(0)) {
		delete item->widget();
		delete item;
	}
	for (int id : m_recent) {
		const Area *area = findArea(m_groups, id);
		if (!area || area->locked)
			continue;
		auto *chip = new QPushButton(qs(area->name), m_recentBox);
		chip->setProperty("kbVariant", QStringLiteral("chip"));
		chip->setProperty("kbOn", id == m_current);
		chip->ensurePolished();
		const auto fullName = qs(area->name);
		const auto name = chip->fontMetrics().elidedText(fullName, Qt::ElideRight, std::max(60, width() - 54));
		chip->setText(QString(name).replace("&", "&&"));
		chip->setToolTip(fullName);
		chip->setAccessibleName(fullName);
		chip->show();
		chip->setCursor(Qt::PointingHandCursor);
		connect(chip, &QPushButton::clicked, this, [this, id] { choose(id); });
		m_recentFlow->addWidget(chip);
	}
}

void AreaPicker::rebuildList()
{
	m_list->clear();
	const QString query = m_search->text().trimmed();
	const auto results = searchAreas(m_groups, ss(query));
	QListWidgetItem *selected = nullptr;
	// Hide optional history first on small work areas. Keep the search position stable.
	const int historyHeight = m_recentFlow->heightForWidth(width() - 18);
	const bool history = query.isEmpty() && m_recentFlow->count() && historyHeight + 232 <= height();
	m_recentBox->setFixedHeight(historyHeight);
	m_recentLabel->setVisible(history);
	m_recentBox->setVisible(history);
	for (const auto &group : results) {
		auto *header = new QListWidgetItem(qs(group.name), m_list);
		header->setFlags(Qt::NoItemFlags);
		for (const auto &area : group.areas) {
			QString text = qs(area.name);
			if (area.locked)
				text += QStringLiteral("  ·  ") + T("Area.Locked");
			auto *item = new QListWidgetItem(text, m_list);
			item->setData(kAreaRole, area.id);
			item->setToolTip(area.locked ? T("Area.LockedHint") : qs(group.name + " › " + area.name));
			if (area.locked) {
				// Bilibili would reject this area at go-live, so it must not look
				// (or behave) like something the person can pick. The tooltip stays.
				item->setFlags(Qt::NoItemFlags);
			} else if (area.id == m_current) {
				item->setData(kCurrentRole, true);
				selected = item;
			}
		}
	}
	if (selected)
		m_list->setCurrentItem(selected);

	const bool empty = m_list->count() == 0;
	m_list->setVisible(!empty);
	m_empty->setVisible(empty);
	// A failed load keeps a visible retry action instead of asking the person to
	// close and reopen the picker.
	m_retry->setVisible(empty && !m_loading && m_groups.empty());
	if (empty)
		m_empty->setText(m_loading          ? T("Area.Loading")
				 : m_groups.empty() ? T("Area.Unavailable")
						    : T("Area.NoMatch").arg(query));
	layout()->activate();
	if (!empty && isVisible())
		revealCurrent(m_list);
}

void AreaPicker::choose(int areaId)
{
	if (areaId <= 0 || !isVisible())
		return; // itemClicked and itemActivated can both fire for one click
	hide();
	emit picked(areaId);
}

bool AreaPicker::eventFilter(QObject *watched, QEvent *event)
{
	// Stands in for the dismissal behaviour a Qt::Popup window gets for free.
	if (isVisible()) {
		if (event->type() == QEvent::MouseButtonPress) {
			auto *mouse = static_cast<QMouseEvent *>(event);
			const QPoint global = mouse ? mouse->globalPosition().toPoint() : QPoint();
			// A press on the anchor button must not dismiss the picker here: the
			// button's own clicked handler toggles it on release, and hiding on
			// press made the picker blink shut and reopen.
			const bool onAnchor = m_anchor && m_anchor->rect().contains(m_anchor->mapFromGlobal(global));
			if (mouse && !onAnchor && !frameGeometry().contains(global))
				hide();
		} else if (event->type() == QEvent::ApplicationDeactivate) {
			hide();
		}
	}
	if (watched == m_search && event->type() == QEvent::KeyPress) {
		auto *key = static_cast<QKeyEvent *>(event);
		if (key->key() == Qt::Key_Escape) {
			hide();
			return true;
		}
		if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up) {
			// Move through selectable rows without leaving the search field.
			int row = m_list->currentRow();
			const int step = key->key() == Qt::Key_Down ? 1 : -1;
			for (int i = row + step; i >= 0 && i < m_list->count(); i += step) {
				if (m_list->item(i)->flags() & Qt::ItemIsSelectable) {
					m_list->setCurrentRow(i);
					break;
				}
			}
			return true;
		}
		if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
			QListWidgetItem *item = m_list->currentItem();
			if (!item || !(item->flags() & Qt::ItemIsSelectable)) {
				for (int i = 0; i < m_list->count(); ++i)
					if (m_list->item(i)->flags() & Qt::ItemIsSelectable) {
						item = m_list->item(i);
						break;
					}
			}
			if (item && item->flags().testFlag(Qt::ItemIsSelectable))
				choose(item->data(kAreaRole).toInt());
			return true;
		}
	}
	return QFrame::eventFilter(watched, event);
}

void AreaPicker::hideEvent(QHideEvent *event)
{
	if (QApplication *app = qobject_cast<QApplication *>(QCoreApplication::instance()))
		app->removeEventFilter(this);
	m_anchor = nullptr;
	QFrame::hideEvent(event);
}

} // namespace kaibo::ui
