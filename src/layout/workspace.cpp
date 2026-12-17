#include "workspace.hpp"

#include <algorithm>
#include <utility>

namespace nexyth
{
    /*!
        Workspace Constructor

        !_ctor
    */
    Workspace::Workspace(std::string shell, int scrollback, std::function<void(int)> onData)
        : shell_(std::move(shell)), scrollback_(scrollback), onData_(std::move(onData)) {}
    //!

    /*!
        Make Pane

        !_method

        ----
    */
    //>>
    std::shared_ptr<Pane> Workspace::makePane(int columns, int rows,
    const std::string& command, const std::string& cwd, const std::string& startupCommand)
    {
        const int id = next_id_++;
        const std::string& launch = command.empty() ? shell_ : command;
        auto pane = std::make_shared<Pane>(id, launch, columns, rows, scrollback_, onData_, cwd, startupCommand);
        pane->start();
        return pane;
    }
    //<<
    //!

    /*!
        Create Initial

        !_method
    */
    void Workspace::createInitial(int columns, int rows)
    {
        if (!tabs_.empty()) return;

        auto pane = makePane(columns, rows);
        Tab tab;
        tab.root = makePaneNode(pane);
        tab.focusId = pane->id();
        tabs_.push_back(tab);

        active_ = 0;
    }
    //!

    /*!
        Tab Label

        !_method
    */
    std::string Workspace::tabLabel(int index) const
    {
        if (index < 0 || index >= static_cast<int>(tabs_.size())) return "?";

        if (!tabs_[static_cast<std::size_t>(index)].name.empty())
        {
            return std::to_string(index + 1) + ": " +
            tabs_[static_cast<std::size_t>(index)].name;
        }

        auto pane = focusedPane();

        if (index == active_ && pane)
        {
            return std::to_string(index + 1) + ": " + pane->title();
        }

        return std::to_string(index + 1) + ": /bin/bash";
    }
    //!

    /*!
        Set Tab Name

        !_method
    */
    void Workspace::setTabName(std::string name)
    {
        if (active_ >= 0 && active_ < static_cast<int>(tabs_.size()))
        {
            tabs_[static_cast<std::size_t>(active_)].name = std::move(name);
        }
    }
    //!

    /*!
        Focus Pane

        !_method
    */
    std::shared_ptr<Pane> Workspace::focusedPane() const
    {
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return nullptr;
        const auto found = findPane(tabs_[active_].root, tabs_[active_].focusId);
        return found ? found->pane : nullptr;
    }
    //!

    /*!
        Check for a Clock Pane

        !_method
    */
    bool Workspace::hasClockPane() const
    {
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return false;
        return nodeHasClockPane(tabs_[active_].root);
    }
    //!

    /*!
        Check a Node for a Clock Pane

        !_method
    */
    bool Workspace::nodeHasClockPane(const NodePtr& node) const
    {
        if (!node) return false;
        if (node->type == Node::Type::Leaf) return node->pane && node->pane->isClock();
        return nodeHasClockPane(node->first) || nodeHasClockPane(node->second);
    }
    //!

    /*!
        Collect Panes

        !_method
    */
    void Workspace::collectPanes(const NodePtr& node, std::vector<int>& out) const
    {
        if (!node) return;

        if (node->type == Node::Type::Leaf)
        {
            if (node->pane) out.push_back(node->pane->id());
            return;
        }
        collectPanes(node->first, out);
        collectPanes(node->second, out);
    }
    //!

    /*!
        Normalize Focus

        !_method
    */
    void Workspace::normalizeFocus(Tab& tab)
    {
        std::vector<int> panes;
        collectPanes(tab.root, panes);

        if (panes.empty())
        {
            tab.focusId = -1;
            return;
        }

        for (int id : panes)
        {
            if (id == tab.focusId) return;
        }

        tab.focusId = panes.front();
    }
    //!

    /*!
        Set Focus

        !_method
    */
    void Workspace::setFocus(int paneId)
    {
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return;
        if (findPane(tabs_[active_].root, paneId)) tabs_[active_].focusId = paneId;
    }
    //!

    /*!
        Swap Panes

        Exchanges the panes held by the two leaf nodes, leaving the split tree,
        ratios and focus id untouched so the focused pane moves to the other
        pane's slot.

        !_method
    */
    void Workspace::swapPanes(int firstId, int secondId)
    {
        if (firstId == secondId) return;
        if (active_ < 0 || active_ >= static_cast<int>(tabs_.size())) return;

        Tab& tab = tabs_[active_];
        const auto first = findPane(tab.root, firstId);
        const auto second = findPane(tab.root, secondId);

        if (!first || !second || !first->pane || !second->pane) return;

        std::swap(first->pane, second->pane);
    }
    //!

    /*!
        Focus Next Pane

        !_method
    */
    void Workspace::focusNextPane()
    {
        std::vector<int> panes;
        collectPanes(tabs_[active_].root, panes);

        if (panes.empty()) return;

        for (std::size_t i = 0; i < panes.size(); ++i)
        {
            if (panes[i] == tabs_[active_].focusId)
            {
                tabs_[active_].focusId = panes[(i + 1) % panes.size()];
                return;
            }
        }

        tabs_[active_].focusId = panes.front();
    }
    //!

    /*!
        Focus Previous Pane

        !_method
    */
    void Workspace::focusPreviousPane()
    {
        std::vector<int> panes;
        collectPanes(tabs_[active_].root, panes);

        if (panes.empty()) return;

        for (std::size_t i = 0; i < panes.size(); ++i)
        {
            if (panes[i] == tabs_[active_].focusId)
            {
                tabs_[active_].focusId =
                panes[(i + panes.size() - 1) % panes.size()];
                return;
            }
        }

        tabs_[active_].focusId = panes.back();
    }
    //!

    /*!
        Select Tab

        !_method
    */
    void Workspace::selectTab(int oneBased)
    {
        const int index = oneBased - 1;
        if (index < 0 || index >= static_cast<int>(tabs_.size())) return;

        active_ = index;
        normalizeFocus(tabs_[active_]);
    }
    //!

    /*!
        New Tab

        !_method
    */
    void Workspace::newTab(int columns, int rows)
    {
        std::string cwd;

        if (auto current = focusedPane()) cwd = current->cwd();

        auto pane = makePane(columns, rows, {}, cwd);
        Tab tab;
        tab.root = makePaneNode(pane);
        tab.focusId = pane->id();
        tabs_.push_back(tab);
        active_ = static_cast<int>(tabs_.size()) - 1;
    }
    //!

    /*!
        Close Tab

        !_method
    */
    void Workspace::closeTab()
    {
        if (tabs_.size() <= 1) return;

        tabs_.erase(tabs_.begin() + active_);

        if (active_ >= static_cast<int>(tabs_.size()))
        {
            active_ = static_cast<int>(tabs_.size()) - 1;
        }

        normalizeFocus(tabs_[active_]);
    }
    //!

    /*!
        Split Focused

        !_method
    */
    void Workspace::splitFocused(bool vertical, int columns, int rows)
    {
        Tab& tab = tabs_[active_];
        if (!tab.root) return;

        auto current = findPane(tab.root, tab.focusId);
        if (!current || !current->pane) return;

        auto fresh = makePane(columns, rows, {}, current->pane->cwd());
        const SplitKind kind = vertical ? SplitKind::SideBySide : SplitKind::Stacked;
        auto split = makeSplitNode(current, makePaneNode(fresh), kind);
        replacePane(tab.root, tab.focusId, split);
        tab.focusId = fresh->id();
    }
    //!

    /*!
        Split Window

        !_method
    */
    void Workspace::splitWindow(bool vertical, int columns, int rows)
    {
        Tab& tab = tabs_[active_];
        if (!tab.root) return;

        std::string cwd;
        const auto current = findPane(tab.root, tab.focusId);

        if (current && current->pane) cwd = current->pane->cwd();

        auto fresh = makePane(columns, rows, {}, cwd);
        const SplitKind kind =
        vertical ? SplitKind::SideBySide : SplitKind::Stacked;
        tab.root = makeSplitNode(tab.root, makePaneNode(fresh), kind);
        tab.focusId = fresh->id();
    }
    //!

    /*!
        Close Pane

        !_method
    */
    void Workspace::closePane(int columns, int rows)
    {
        Tab& tab = tabs_[active_];
        auto current = findPane(tab.root, tab.focusId);

        if (!current) return;
        if (!current->pane) return;

        std::vector<int> panes;
        collectPanes(tab.root, panes);

        if (panes.size() == 1)
        {
            const std::string command = current->pane->command();
            const std::string cwd = current->pane->cwd();
            const std::string startup = current->pane->startupCommand();
            auto fresh = makePane(columns, rows, command, cwd, startup);
            current->pane = fresh;
            tab.focusId = fresh->id();
            return;
        }

        auto parent = findParent(tab.root, tab.focusId);
        if (!parent) return;

        const bool isFirst = parent->first && findPane(parent->first, tab.focusId);
        const auto replacement = isFirst ? parent->second : parent->first;
        replaceNode(tab.root, parent, replacement);
        std::vector<int> remaining;
        collectPanes(tab.root, remaining);
        tab.focusId = remaining.empty() ? -1 : remaining.front();
    }
    //!

    /*!
        Snapshot One Node

        !_method
    */
    LayoutNodePtr Workspace::snapshotNode(const NodePtr& node) const
    {
        auto result = std::make_shared<LayoutNode>();

        if (!node) return result;

        if (node->type == Node::Type::Leaf)
        {
            if (node->pane)
            {
                result->pane.command = node->pane->command();
                result->pane.cwd = node->pane->cwd();
                result->pane.startupCommand = node->pane->startupCommand();
            }
            return result;
        }

        result->type = LayoutNode::Type::Split;
        result->vertical = node->kind == SplitKind::SideBySide;
        result->ratio = node->ratio;
        result->first = snapshotNode(node->first);
        result->second = snapshotNode(node->second);
        return result;
    }
    //!

    /*!
        Restore One Node

        !_method
    */
    NodePtr Workspace::restoreNode(const LayoutNodePtr& node, int width, int height)
    {
        if (!node || node->type == LayoutNode::Type::Leaf)
        {
            const std::string command = node ? node->pane.command : std::string();
            const std::string cwd = node ? node->pane.cwd : std::string();
            const std::string startup = node ? node->pane.startupCommand : std::string();
            return makePaneNode(makePane(std::max(1, width - 2), std::max(1, height - 2),
            command, cwd, startup));
        }

        const bool sideBySide = node->vertical;
        const int total = sideBySide ? width : height;
        int firstSize = static_cast<int>(total * std::clamp(node->ratio, 0.05, 0.95));
        firstSize = std::clamp(firstSize, 1, std::max(1, total - 1));

        if (sideBySide)
        {
            return makeSplitNode(
            restoreNode(node->first, firstSize, height),
            restoreNode(node->second, width - firstSize, height),
            SplitKind::SideBySide, node->ratio);
        }

        return makeSplitNode(
        restoreNode(node->first, width, firstSize),
        restoreNode(node->second, width, height - firstSize),
        SplitKind::Stacked, node->ratio);
    }
    //!

    /*!
        Snapshot the Workspace

        Captures tabs, split geometry, tab names, focused panes and each
        pane's launch command and best-effort working directory.

        !_method
    */
    LayoutSnapshot Workspace::snapshot() const
    {
        LayoutSnapshot result;
        result.activeIndex = active_;

        for (const auto& tab : tabs_)
        {
            LayoutTab saved;
            saved.name = tab.name;
            saved.root = snapshotNode(tab.root);

            std::vector<int> panes;
            collectPanes(tab.root, panes);

            const auto found = std::find(panes.begin(), panes.end(), tab.focusId);

            if (found != panes.end())
            {
                saved.focusIndex = static_cast<int>(std::distance(panes.begin(), found));
            }

            result.tabs.push_back(saved);
        }

        return result;
    }
    //!

    /*!
        Restore a Workspace

        Existing panes are stopped and recreated from the snapshot. Live
        processes, terminal scrollback and application state are not saved.

        !_method
    */
    void Workspace::restore(const LayoutSnapshot& snapshot, int width, int height)
    {
        if (snapshot.tabs.empty()) return;

        tabs_.clear();
        active_ = 0;
        next_id_ = 1;

        for (const auto& saved : snapshot.tabs)
        {
            Tab tab;
            tab.name = saved.name;
            tab.root = restoreNode(saved.root, width, height);

            std::vector<int> panes;
            collectPanes(tab.root, panes);

            if (panes.empty())
            {
                auto pane = makePane(std::max(1, width - 2), std::max(1, height - 2));
                tab.root = makePaneNode(pane);
                panes.push_back(pane->id());
            }

            const int index = std::clamp(saved.focusIndex, 0, static_cast<int>(panes.size()) - 1);
            tab.focusId = panes[static_cast<std::size_t>(index)];
            tabs_.push_back(std::move(tab));
        }

        active_ = std::clamp(snapshot.activeIndex, 0, static_cast<int>(tabs_.size()) - 1);
    }
    //!

    /*!
        Reset to the Initial Workspace

        Recreates a single fresh tab and pane, discarding every current tab,
        split and pane, exactly as when the application first starts.

        !_method
    */
    void Workspace::reset(int columns, int rows)
    {
        tabs_.clear();
        active_ = 0;
        next_id_ = 1;
        createInitial(columns, rows);
    }
    //!
}
