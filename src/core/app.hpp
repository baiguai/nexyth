#pragma once

#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ftxui/component/component_base.hpp"
#include "ftxui/component/screen_interactive.hpp"
#include "ftxui/dom/elements.hpp"
#include "ftxui/dom/node.hpp"

#include "../config/config.hpp"
#include "../layout/workspace.hpp"
#include "../ui/renderer.hpp"
#include "mode.hpp"

namespace nexyth
{
    /*!
        Overlay Enum Class
    */
    //>>
    enum class Overlay { None, Help, Tabs, Themes, Rename, LayoutSave, Layouts, PaneCommand };
    //<<
    //!

    /*!
        Help Entry Struct

        One row of the key binding list plus the raw data needed to locate an
        extended help file on disk.
    */
    //>>
    struct HelpEntry
    {
        Mode mode = Mode::Normal;
        std::string key;
        std::string display;
        std::string action;
    };
    //<<
    //!

    /*!
        App Class
    */
    class App : public ftxui::ComponentBase
    {
        /*!
            Public Members
        */
        public:
            //>>
            App(ftxui::ScreenInteractive* screen, std::string configPath);
            ~App() override;

            ftxui::Element OnRender() override;
            bool OnEvent(ftxui::Event event) override;

            Config& config() { return config_; }
            Workspace& workspace() { return workspace_; }
            Renderer& renderer() { return renderer_; }
            Mode mode() const { return mode_; }
            Overlay overlay() const { return overlay_; }
            bool zoom() const { return zoom_; }
            bool clockActive() const { return clock_active_; }
            int clockPaneId() const { return clock_pane_id_; }
            bool helpVisible() const { return overlay_ == Overlay::Help; }
            std::string pendingKeys() const { return pending_; }
            std::string statusMessage() const;
            std::string helpFilter() const { return help_filter_; }
            bool helpFiltering() const { return help_filtering_; }
            std::size_t helpOffset() const { return help_offset_; }
            std::size_t helpSelected() const { return help_selected_; }
            bool helpDetail() const { return help_detail_; }
            const std::string& helpDetailTitle() const { return help_detail_title_; }
            const std::vector<std::string>& helpDetailLines() const { return help_detail_lines_; }
            bool selecting() const { return selecting_; }
            bool resizeMode() const { return resize_mode_; }
            std::size_t themeIndex() const { return theme_index_; }
            std::string renameBuffer() const { return rename_buffer_; }
            std::string layoutBuffer() const { return layout_buffer_; }
            std::string paneCommandBuffer() const { return pane_command_buffer_; }
            const std::vector<std::string>& layoutNames() const { return layout_names_; }
            std::size_t layoutIndex() const { return layout_index_; }
            std::string layoutFilter() const { return layout_filter_; }
            bool layoutFiltering() const { return layout_filtering_; }
            bool layoutSaveSelected() const { return layout_save_selected_; }
            std::vector<std::string> filteredLayoutNames() const;
            std::vector<std::string> filteredLayoutSaveNames() const;
            std::vector<HelpEntry> helpEntries() const;

            void refresh();
            void statusMessage(std::string message);
            void quit();
            void runCommand(const std::string& name,
            const std::vector<std::string>& args);

            void setMode(Mode mode);
            void enterNormal(bool home = false, bool end = false);
            void enterVisual();
            void startSelection();
            void exitVisual();
            void toggleHelp();
            void closeOverlay();
            void toggleTabs();
            void toggleThemes();
            void themeNext();
            void themePrevious();
            void themeApply();
            void themeCancel();
            void startRenameTab();
            void appendRenameChar(char character);
            void backspaceRenameChar();
            void renameTabApply();
            void renameTabCancel();
            void startLayoutSave();
            void resetLayout();
            void startPaneCommand();
            void appendPaneCommandChar(char character);
            void newlinePaneCommand();
            void backspacePaneCommand();
            void paneCommandApply();
            void paneCommandCancel();
            void appendLayoutChar(char character);
            void backspaceLayoutChar();
            void layoutSaveNext();
            void layoutSavePrevious();
            void layoutSaveApply();
            void layoutSaveCancel();
            void toggleLayoutList();
            void layoutListNext();
            void layoutListPrevious();
            void layoutListApply();
            void layoutListDelete();
            void layoutListCancel();
            void appendLayoutFilter(char character);
            void backspaceLayoutFilter();
            void clearLayoutFilter();
            void helpScroll(int delta);
            void helpMove(int delta);
            void helpOpenDetail();
            void helpCloseDetail();
            void appendHelpFilter(char character);
            void backspaceHelpFilter();
            void toggleZoom();
            void toggleResizeMode();
            void toggleClock();
            void closeClock();

            void focusDirection(int dx, int dy);
            void swapDirection(int dx, int dy);
            void focusNext();
            void focusPrevious();
            void splitFocused(bool vertical);
            void splitWindow(bool vertical);
            void closePane();
            void newTab();
            void closeTab();
            void selectTab(int oneBased);
            void nextTab();
            void previousTab();

            void resizeFocused(int dx, int dy, int amount = 0);
            void resizeEqual();
            void scroll(int delta);
            void scrollToEdge(bool top);
            void moveNavigation(int dx, int dy);
            void moveNavigationWord(int direction);
            void moveNavigationWordEnd();
            void moveNavigationEdge(bool top, bool line);
            void selectHere();
            void yank(bool wholeLine);
            void paste();
            void openPaneInEditor();
            void sendKeys(const std::string& data);
            //<<
        //!

        /*!
            Private Members
        */
        private:
            //>>
            void refreshLoop();
            int paneIdInDirection(int dx, int dy) const;
            bool handleKey(const ftxui::Event& event);
            bool handleMouse(ftxui::Event event);
            void clearPending();
            void emitClipboard(const std::string& text);
            void applyTheme(const Theme& theme);

            ftxui::ScreenInteractive* screen_ = nullptr;
            Config config_;
            Workspace workspace_;
            Renderer renderer_;
            Mode mode_ = Mode::Normal;
            Overlay overlay_ = Overlay::None;
            bool zoom_ = false;
            bool resize_mode_ = false;
            bool selecting_ = false;
            std::atomic<bool> clock_active_{false};
            std::atomic<bool> clock_pane_visible_{false};
            int clock_pane_id_ = -1;
            std::string pending_;
            std::string message_;
            std::string help_filter_;
            bool help_filtering_ = false;
            std::string rename_buffer_;
            std::string layout_buffer_;
            std::string pane_command_buffer_;
            std::vector<std::string> layout_names_;
            std::size_t layout_index_ = 0;
            std::string layout_filter_;
            bool layout_filtering_ = false;
            bool layout_save_selected_ = false;
            std::string clipboard_;
            std::size_t help_offset_ = 0;
            std::size_t help_selected_ = 0;
            bool help_detail_ = false;
            std::string help_detail_title_;
            std::vector<std::string> help_detail_lines_;
            std::size_t theme_index_ = 0;
            std::chrono::steady_clock::time_point pending_time_;
            std::chrono::steady_clock::time_point message_time_;
            std::chrono::steady_clock::time_point last_escape_time_;
            std::atomic<bool> refresh_pending_{false};
            std::atomic<bool> refresh_running_{true};
            std::thread refresh_thread_;
            mutable std::mutex message_mutex_;
            //<<
        //!
    };
    //!

}
