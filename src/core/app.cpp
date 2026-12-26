#include "app.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "ftxui/component/screen_interactive.hpp"
#include "ftxui/dom/canvas.hpp"
#include "ftxui/screen/screen.hpp"
#include "ftxui/screen/terminal.hpp"

#include "../config/keys.hpp"
#include "../core/action.hpp"
#include "../layout/layout_store.hpp"
#include "../layout/node.hpp"
#include "../utils.hpp"

namespace nexyth
{
    /*>
        Helper Methods
    */
        namespace
        {
            /*!
                Refresh Token

            */
            //>>
            constexpr const char* kRefreshToken = "__nexyth_refresh__";
            //<<
            //!

            /*!
                Unescape Keys

                !_method
            */
            std::string unescapeKeys(const std::string& text)
            {
                std::string result;

                for (std::size_t i = 0; i < text.size(); ++i)
                {
                    if (text[i] != '\\' || i + 1 >= text.size())
                    {
                        result += text[i];
                        continue;
                    }

                    const char next = text[++i];

                    if (next == 'n') result += '\n';
                    else if (next == 'r') result += '\r';
                    else if (next == 't') result += '\t';
                    else if (next == 'e') result += '\x1B';
                    else if (next == '\\') result += '\\';
                    else
                    {
                        result += '\\';
                        result += next;
                    }
                }
                return result;
            }
            //!

            /*!
                Case Insensitive Contains

                !_method
            */
            bool containsInsensitive(const std::string& haystack, const std::string& needle)
            {
                return lower(haystack).find(lower(needle)) != std::string::npos;
            }
            //!

            /*!
                Help Mode Token

                Maps a mode to the token used in the config file and in the
                extended help file names (plex_p.txt, normal_CR.txt, ...).

                !_method
            */
            std::string helpModeToken(Mode mode)
            {
                switch (mode)
                {
                    case Mode::Normal: return "plex";
                    case Mode::Insert: return "normal";
                    case Mode::Visual: return "visual";
                }
                return "plex";
            }
            //!

            /*!
                Sanitize Help Key

                Strips the angle brackets used by special key tokens and swaps
                path separators so the result is safe inside a file name.

                !_method
            */
            std::string sanitizeHelpKey(const std::string& key)
            {
                std::string result;

                for (char c : key)
                {
                    if (c == '<' || c == '>') continue;
                    if (c == '/' || c == '\\' || c == ':') result += '_';
                    else result += c;
                }

                return result;
            }
            //!

            /*!
                Help Key File Token

                Produces a portable file-name token for a key. Single punctuation
                characters are translated to names so help files use only letters,
                digits, '_' and '-'.

                !_method
            */
            std::string helpKeyFileToken(const std::string& key)
            {
                if (key.size() == 1)
                {
                    if (key[0] == '<') return "less";
                    if (key[0] == '>') return "greater";
                }

                const std::string clean = sanitizeHelpKey(key);

                if (clean.size() == 1)
                {
                    const char c = clean[0];
                    switch (c)
                    {
                        case '%': return "percent";
                        case '?': return "question";
                        case '|': return "pipe";
                        case '\\': return "backslash";
                        case '/': return "slash";
                        case '=': return "equals";
                        case '-': return "-";
                        case '_': return "_";
                        case '$': return "dollar";
                        case '*': return "star";
                        case '#': return "hash";
                        case '+': return "plus";
                        case '!': return "exclam";
                        case '@': return "at";
                        case '^': return "caret";
                        case '&': return "amp";
                        case '.': return "dot";
                        case ',': return "comma";
                        case ';': return "semicolon";
                        case ':': return "colon";
                        case '~': return "tilde";
                        case '`': return "backtick";
                        case '\'': return "squote";
                        case '"': return "dquote";
                        case '(': return "lparen";
                        case ')': return "rparen";
                        case '[': return "lbracket";
                        case ']': return "rbracket";
                        case '{': return "lbrace";
                        case '}': return "rbrace";
                        default: break;
                    }
                }

                std::string result;
                result.reserve(clean.size());
                for (unsigned char c : clean)
                {
                    const bool ok = (c >= 'a' && c <= 'z') ||
                                    (c >= 'A' && c <= 'Z') ||
                                    (c >= '0' && c <= '9') ||
                                    c == '_' || c == '-';
                    if (ok) result += static_cast<char>(c);
                    else
                    {
                        static const char* hex = "0123456789ABCDEF";
                        result += 'x';
                        result += hex[(c >> 4) & 0xF];
                        result += hex[c & 0xF];
                    }
                }
                return result.empty() ? "key" : result;
            }
            //!

            /*!
                Wrap Help Lines

                Soft-wraps text on word boundaries so extended help fits the
                dialog, preserving intentional blank lines.

                !_method
            */
            std::vector<std::string> wrapHelpLines(const std::vector<std::string>& lines, int width)
            {
                std::vector<std::string> result;
                const int limit = std::max(1, width);

                for (const auto& line : lines)
                {
                    if (line.empty() || static_cast<int>(line.size()) <= limit)
                    {
                        result.push_back(line);
                        continue;
                    }

                    std::string current;
                    std::istringstream stream(line);
                    std::string word;

                    while (stream >> word)
                    {
                        if (current.empty())
                        {
                            current = word;
                        }
                        else if (static_cast<int>(current.size() + 1 + word.size()) <= limit)
                        {
                            current += " " + word;
                        }
                        else
                        {
                            result.push_back(current);
                            current = word;
                        }

                        while (static_cast<int>(current.size()) > limit)
                        {
                            result.push_back(current.substr(0, static_cast<std::size_t>(limit)));
                            current.erase(0, static_cast<std::size_t>(limit));
                        }
                    }

                    result.push_back(current);
                }

                if (result.empty()) result.emplace_back("");
                return result;
            }
            //!

            /*!
                For Each Split

                !_method
            */
            void forEachSplit(const NodePtr& node, const std::function<void(const NodePtr&)>& callback)
            {
                if (!node || node->type != Node::Type::Split) return;

                callback(node);
                forEachSplit(node->first, callback);
                forEachSplit(node->second, callback);
            }
            //!

#ifdef _WIN32
            bool writeWindowsClipboard(const std::string& text)
            {
                if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
                const int required = MultiByteToWideChar(
                    CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                    static_cast<int>(text.size()), nullptr, 0);
                if (required <= 0) return false;

                std::vector<wchar_t> wide(static_cast<std::size_t>(required) + 1, L'\0');
                if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                        static_cast<int>(text.size()), wide.data(),
                                        required) != required)
                {
                    return false;
                }

                const HGLOBAL memory =
                    GlobalAlloc(GMEM_MOVEABLE, wide.size() * sizeof(wchar_t));
                if (memory == nullptr) return false;
                wchar_t* destination = static_cast<wchar_t*>(GlobalLock(memory));
                if (destination == nullptr)
                {
                    GlobalFree(memory);
                    return false;
                }
                std::copy(wide.begin(), wide.end(), destination);
                GlobalUnlock(memory);

                if (!OpenClipboard(nullptr))
                {
                    GlobalFree(memory);
                    return false;
                }
                EmptyClipboard();
                const HANDLE result = SetClipboardData(CF_UNICODETEXT, memory);
                CloseClipboard();
                if (result == nullptr)
                {
                    GlobalFree(memory);
                    return false;
                }
                return true;
            }
#else
            /*!
                Run Clipboard Command

                !_method
            */
            bool runClipboardCommand(const std::vector<std::string>& argv, const std::string& text)
            {
                int pipes[2];
                if (pipe(pipes) != 0) return false;
                const pid_t pid = fork();

                if (pid < 0)
                {
                    close(pipes[0]);
                    close(pipes[1]);
                    return false;
                }

                if (pid == 0)
                {
                    close(pipes[1]);
                    dup2(pipes[0], STDIN_FILENO);
                    close(pipes[0]);
                    const int devnull = open("/dev/null", O_WRONLY);

                    if (devnull >= 0)
                    {
                        dup2(devnull, STDOUT_FILENO);
                        dup2(devnull, STDERR_FILENO);
                        close(devnull);
                    }

                    std::vector<char*> args;

                    for (const auto& argument : argv)
                    {
                        args.push_back(const_cast<char*>(argument.c_str()));
                    }

                    args.push_back(nullptr);
                    execvp(args[0], args.data());
                    _exit(127);
                }

                close(pipes[0]);
                struct sigaction ignorePipe {};
                struct sigaction previousPipe {};
                ignorePipe.sa_handler = SIG_IGN;
                sigemptyset(&ignorePipe.sa_mask);
                sigaction(SIGPIPE, &ignorePipe, &previousPipe);
                std::size_t offset = 0;

                while (offset < text.size())
                {
                    const ssize_t written =
                    write(pipes[1], text.data() + offset, text.size() - offset);

                    if (written > 0)
                    {
                        offset += static_cast<std::size_t>(written);
                        continue;
                    }
                    if (written < 0 && errno == EINTR) continue;
                    break;
                }

                close(pipes[1]);
                sigaction(SIGPIPE, &previousPipe, nullptr);

                int status = 0;

                while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
                {
                }

                return WIFEXITED(status) && WEXITSTATUS(status) == 0;
            }
            //!
#endif

            /*!
                Write System Clipboard

                !_method
            */
            bool writeSystemClipboard(const std::string& text)
            {
#ifdef _WIN32
                return writeWindowsClipboard(text);
#else
                /*|
                    Commands:

                */
                //>>
                static const std::vector<std::vector<std::string>> commands = {
                    {"wl-copy"},
                    {"xclip", "-selection", "clipboard"},
                    {"xsel", "--clipboard", "--input"},
                    {"pbcopy"},
                    {"clip.exe"},
                };
                //<<
                //!

                for (const auto& command : commands)
                {
                    if (runClipboardCommand(command, text)) return true;
                }
                return false;
#endif
            }
            //!
        }
    //!

    namespace
    {
        /*!
            Cursor Node

            Sets the native terminal cursor during element rendering, after
            ftxui's DOM Render pass has applied its own (hidden) cursor state.
            A bar cursor sits at the left edge of the cell, leaving the cell's
            character visible.
        */
        //>>
        class CursorNode : public ftxui::Node
        {
            public:
                CursorNode(ftxui::Element child, std::optional<Pos> position)
                    : ftxui::Node({std::move(child)}), position_(position) {}

                void SetBox(ftxui::Box box) override
                {
                    ftxui::Node::SetBox(box);
                    children_[0]->SetBox(box);
                }

                void Render(ftxui::Screen& screen) override
                {
                    ftxui::Node::Render(screen);

                    ftxui::Screen::Cursor cursor;
                    if (position_)
                    {
                        cursor.x = position_->x;
                        cursor.y = position_->y;
                        cursor.shape = ftxui::Screen::Cursor::Bar;
                    }
                    else
                    {
                        cursor.shape = ftxui::Screen::Cursor::Hidden;
                    }
                    screen.SetCursor(cursor);
                }

            private:
                std::optional<Pos> position_;
        };
        //<<
        //!
    }
    //!

    /*>
        Ftxui Methods
    */
        /*!
            Ftxui App

        */
        //>>
        App::App(ftxui::ScreenInteractive* screen, std::string configPath)
            : screen_(screen),
              config_(Config::load(configPath)),
              workspace_(config_.settings.shell, config_.settings.scrollback,
                         [this](int) { refresh(); }),
              renderer_(*this)
        {
            workspace_.createInitial(80, 24);
            for (const auto& error : config_.errors) statusMessage(error);
            refresh_thread_ = std::thread([this] { refreshLoop(); });
        }
        //<<
        //!

        /*!
            Ftxui App Destructor

        */
        //>>
        App::~App()
        {
            refresh_running_.store(false, std::memory_order_relaxed);
            if (refresh_thread_.joinable()) refresh_thread_.join();
        }
        //<<
        //!

        /*!
            Ftxui Render

        */
        //>>
        ftxui::Element App::OnRender()
        {
            const auto size = ftxui::Terminal::Size();
            const int width = std::max(10, size.dimx);
            const int height = std::max(4, size.dimy);
            clock_pane_visible_.store(workspace_.hasClockPane(), std::memory_order_relaxed);
            renderer_.computeLayout(width, height);

            return std::make_shared<CursorNode>(
            ftxui::canvas(width, height, [this, width, height](ftxui::Canvas& c)
            {
                renderer_.draw(c, width, height);
            }) | ftxui::flex,
            renderer_.terminalCursorScreenPosition());
        }
        //<<
        //!

        /*!
            Ftxui On Event

            !_method
        */
        bool App::OnEvent(ftxui::Event event)
        {
            if (event.input() == kRefreshToken) return true;
            if (event.is_mouse()) return handleMouse(event);
            if (event.input().empty()) return false;
            return handleKey(event);
        }
        //!

        /*!
            HandleKey

            In NORMAL mode, a single Escape is forwarded to the focused pane.
            A second Escape within 350 ms, or fused <Esc><Esc> input, is treated
            as <C-Esc> so the configured plex binding can leave NORMAL mode.
            Because forwarding is immediate, a slower double Escape can also be
            seen by the child before PLEX is entered. Overlays, resize mode, and
            the clock still consume Escape before the forwarding path.

            In NORMAL mode, Ctrl+C is forwarded to the focused pane so it can
            interrupt the child process. Because some host terminals consume a
            literal Ctrl+C first, the default config also binds Ctrl+K to the
            interrupt action, which writes Ctrl+C to the focused pane. In the
            other modes Ctrl+C is left unhandled so FTXUI's SIGINT handling
            exits Nexyth as before.

            !_method
        */
        bool App::handleKey(const ftxui::Event& event)
        {
            const std::string raw = event.input();
            std::string token = keys::normalizeToken(raw);

            /*>
                Escape Escape Key (C-Esc)
            */
            //>>
            if (raw == "\x1B\x1B") token = "<C-Esc>";
            //<<
            //!

            /*>
                Escape the Clock
            */
            //>>
            if (raw == "\x1B" && mode_ == Mode::Insert)
            {
                const auto now = std::chrono::steady_clock::now();

                if (now - last_escape_time_ < std::chrono::milliseconds(350))
                {
                    token = "<C-Esc>";
                    last_escape_time_ = {};
                }
                else
                {
                    last_escape_time_ = now;
                }
            }
            //<<
            //!

            /*>
                Empty Key Check
            */
            //>>
            if (token.empty()) return false;
            //<<
            //!

            /*>
                Ctrl+C INSERT
                If we are in INSERT mode, don't capture Ctrl+c
            */
            //>>
            if (token == "<C-c>" && mode_ != Mode::Insert) return false;
            //<<
            //!

            /*>
                Exit the Clock (q)
            */
            //>>
            if (clock_active_ && (token == "q" || mode_ == Mode::Insert))
            {
                if (auto pane = workspace_.focusedPane())
                {
                    if (pane->id() == clock_pane_id_)
                    {
                        closeClock();
                        return true;
                    }
                }
            }
            //<<
            //!

            /*>
                Rename Dialog Keys
            */
            if (overlay_ == Overlay::Rename)
            {
                /*>
                    Escape - Rename
                */
                //>>
                    if (token == "<Esc>")
                    {
                        renameTabCancel();
                        return true;
                    }
                //<<
                //!

                /*>
                    Return - Rename
                */
                //>>
                    if (token == "<CR>")
                    {
                        renameTabApply();
                        return true;
                    }
                //<<
                //!

                /*>
                    Backspace - Rename
                */
                //>>
                    if (token == "<BS>" || raw == "\x7F")
                    {
                        backspaceRenameChar();
                        return true;
                    }
                //<<
                //!

                /*>
                    Space - Rename
                */
                //>>
                    if (raw.size() == 1 && static_cast<unsigned char>(raw[0]) >= 0x20)
                    {
                        appendRenameChar(raw[0]);
                        return true;
                    }
                //<<
                //!

                return true;
            }
            //!

            /*>
                Save Layout Dialog Keys
            */
            if (overlay_ == Overlay::LayoutSave)
            {
                /*>
                    Up - Save Layout
                */
                //>>
                    if (token == "<Up>")
                    {
                        layoutSavePrevious();
                        return true;
                    }
                //<<
                //!

                /*>
                    Down - Save Layout
                */
                //>>
                    if (token == "<Down>")
                    {
                        layoutSaveNext();
                        return true;
                    }
                //<<
                //!

                /*>
                    Escape - Save Layout
                */
                //>>
                    if (token == "<Esc>")
                    {
                        layoutSaveCancel();
                        return true;
                    }
                //<<
                //!

                /*>
                    Return - Save Layout
                */
                //>>
                    if (token == "<CR>")
                    {
                        layoutSaveApply();
                        return true;
                    }
                //<<
                //!

                /*>
                    Backspace - Save Layout
                */
                //>>
                    if (token == "<BS>" || raw == "\x7F")
                    {
                        backspaceLayoutChar();
                        return true;
                    }
                //<<
                //!

                /*>
                    Space - Save Layout
                */
                //>>
                    if (raw.size() == 1 && static_cast<unsigned char>(raw[0]) >= 0x20)
                    {
                        appendLayoutChar(raw[0]);
                        return true;
                    }
                //<<
                //!

                return true;
            }
            //!

            /*>
                Pane Keys
            */
            if (overlay_ == Overlay::PaneCommand)
            {
                /*>
                    Escape - Pane
                */
                //>>
                    if (token == "<Esc>")
                    {
                        paneCommandCancel();
                        return true;
                    }
                //<<
                //!

                /*>
                    Ctrl+s - Pane
                    Save the current pane command.
                */
                //>>
                    if (token == "<C-s>")
                    {
                        paneCommandApply();
                        return true;
                    }
                //<<
                //!

                /*>
                    Enter - Pane
                */
                //>>
                    if (token == "<CR>" || token == "Enter")
                    {
                        newlinePaneCommand();
                        return true;
                    }
                //<<
                //!

                /*>
                    Backspace - Pane
                */
                //>>
                    if (token == "<BS>" || raw == "\x7F")
                    {
                        backspacePaneCommand();
                        return true;
                    }
                //<<
                //!

                /*>
                    Space - Pane
                */
                //>>
                    if (raw.size() == 1 && static_cast<unsigned char>(raw[0]) >= 0x20)
                    {
                        appendPaneCommandChar(raw[0]);
                        return true;
                    }
                //<<
                //!

                return true;
            }
            //!

            /*>
                Layouts List Keys
            */
            if (overlay_ == Overlay::Layouts)
            {
                /*>
                    Up - Layouts
                */
                //>>
                    if (token == "<Up>")
                    {
                        layoutListPrevious();
                        return true;
                    }
                //<<
                //!

                /*>
                    Down - Layouts
                */
                //>>
                    if (token == "<Down>")
                    {
                        layoutListNext();
                        return true;
                    }
                //<<
                //!

                /*>
                    Backspace - Layouts
                */
                //>>
                    if (token == "<BS>" || raw == "\x7F")
                    {
                        backspaceLayoutFilter();
                        return true;
                    }
                //<<
                //!

                /*>
                    Escape - Layouts
                */
                //>>
                    if (token == "<Esc>")
                    {
                        if (layout_filtering_) clearLayoutFilter();
                        else layoutListCancel();
                        return true;
                    }
                //<<
                //!

                /*>
                    Layouts - Filtered Keys
                */
                if (layout_filtering_)
                {
                    /*>
                        Enter - Filtered Layouts
                    */
                    //>>
                        if (token == "<CR>" || token == "Enter")
                        {
                            layoutListApply();
                            return true;
                        }
                    //<<
                    //!

                    /*>
                        D - Layouts
                    */
                    //>>
                        if (token == "D")
                        {
                            layoutListDelete();
                            return true;
                        }
                    //<<
                    //!

                    /*>
                        Space - Filtered Layouts
                    */
                    //>>
                        if (raw.size() == 1 && static_cast<unsigned char>(raw[0]) >= 0x20)
                        {
                            appendLayoutFilter(raw[0]);
                            return true;
                        }
                    //<<
                    //!

                    return true;
                }
                //!

                /*>
                    k - Layouts
                */
                //>>
                    if (token == "k")
                    {
                        layoutListPrevious();
                        return true;
                    }
                //<<
                //!

                /*>
                    j - Layouts
                */
                //>>
                    if (token == "j")
                    {
                        layoutListNext();
                        return true;
                    }
                //<<
                //!

                /*>
                    Enter - Layouts
                */
                //>>
                    if (token == "<CR>" || token == "Enter")
                    {
                        layoutListApply();
                        return true;
                    }
                //<<
                //!

                /*>
                    D - Layouts
                */
                //>>
                    if (token == "D")
                    {
                        layoutListDelete();
                        return true;
                    }
                //<<
                //!

                /*>
                    q - Layouts
                */
                //>>
                    if (token == "q")
                    {
                        layoutListCancel();
                        return true;
                    }
                //<<
                //!

                /*>
                    / - Layouts
                */
                //>>
                    if (token == "/")
                    {
                        layout_filtering_ = true;
                        layout_filter_.clear();
                        layout_index_ = 0;
                        refresh();
                        return true;
                    }
                //<<
                //!

                /*>
                    Space - Layouts
                */
                //>>
                    if (raw.size() == 1 && static_cast<unsigned char>(raw[0]) >= 0x20)
                    {
                        appendLayoutFilter(raw[0]);
                        return true;
                    }
                //<<
                //!

                return true;
            }
            //!

            /*>
                Help Keys
            */
            if (overlay_ == Overlay::Help)
            {
                /*>
                    Help Detail Keys
                */
                if (help_detail_)
                {
                    /*>
                        Escape - Detailed Help
                    */
                    //>>
                        if (token == "<Esc>" || token == "<CR>")
                        {
                            helpCloseDetail();
                            return true;
                        }
                    //<<
                    //!

                    /*>
                        Up - Detailed Help
                    */
                    //>>
                        if (token == "<Up>" || token == "<C-u>")
                        {
                            helpScroll(-1);
                            return true;
                        }
                    //<<
                    //!

                    /*>
                        Down - Detailed Help
                    */
                    //>>
                        if (token == "<Down>" || token == "<C-d>")
                        {
                            helpScroll(1);
                            return true;
                        }
                    //<<
                    //!
                    return true;
                }
                //!

                /*>
                    Up - Help
                */
                //>>
                    if (token == "<Up>")
                    {
                        helpMove(-1);
                        return true;
                    }
                //<<
                //!

                /*>
                    Down - Help
                */
                //>>
                    if (token == "<Down>")
                    {
                        helpMove(1);
                        return true;
                    }
                //<<
                //!

                /*>
                    Control+u - Help
                */
                //>>
                    if (token == "<C-u>")
                    {
                        helpScroll(-1);
                        return true;
                    }
                //<<
                //!

                /*>
                    Control+d - Help
                */
                //>>
                    if (token == "<C-d>")
                    {
                        helpScroll(1);
                        return true;
                    }
                //<<
                //!

                /*>
                    Backspace - Help
                */
                //>>
                    if (token == "<BS>" || raw == "\x7F")
                    {
                        backspaceHelpFilter();
                        return true;
                    }
                //<<
                //!

                /*>
                    Escape - Help
                */
                //>>
                    if (token == "<Esc>")
                    {
                        if (help_filtering_)
                        {
                            help_filtering_ = false;
                            help_filter_.clear();
                            help_offset_ = 0;
                            help_selected_ = 0;
                            refresh();
                        }
                        else
                        {
                            closeOverlay();
                        }
                        return true;
                    }
                //<<
                //!

                /*>
                    Return - Help
                */
                //>>
                    if (token == "<CR>")
                    {
                        helpOpenDetail();
                        return true;
                    }
                //<<
                //!

                /*>
                    / - Help
                */
                //>>
                    if (token == "/" && !help_filtering_)
                    {
                        help_filtering_ = true;
                        help_filter_.clear();
                        help_offset_ = 0;
                        help_selected_ = 0;
                        refresh();
                        return true;
                    }
                //<<
                //!

                /*>
                    Space - Help
                */
                //>>
                    if (raw.size() == 1 && static_cast<unsigned char>(raw[0]) >= 0x20)
                    {
                        appendHelpFilter(raw[0]);
                        return true;
                    }
                //<<
                //!

                return true;
            }
            //!

            /*>
                Escape / q - Tabs
            */
            //>>
                if (overlay_ == Overlay::Tabs) {
                    if (token == "<Esc>" || token == "q")
                    {
                        closeOverlay();
                        return true;
                    }

                    if (token.size() == 1 && std::isdigit(static_cast<unsigned char>(token[0])))
                    {
                        selectTab(token[0] - '0');
                        closeOverlay();
                        return true;
                    }

                    return true;
                }
            //<<
            //!

            /*>
                Themes Keys
            */
            if (overlay_ == Overlay::Themes)
            {
                /*>
                    Escape - Themes
                */
                //>>
                    if (token == "<Esc>" || token == "q" || (token == "?" && !help_filtering_))
                    {
                        themeCancel();
                        return true;
                    }
                //<<
                //!

                /*>
                    Up - Themes
                */
                //>>
                    if (token == "<Up>" || token == "k")
                    {
                        themePrevious();
                        return true;
                    }
                //<<
                //!

                /*>
                    Down - Themes
                */
                //>>
                    if (token == "<Down>" || token == "j")
                    {
                        themeNext();
                        return true;
                    }
                //<<
                //!

                /*>
                    Return - Themes
                */
                //>>
                    if (token == "<CR>" || token == "Enter")
                    {
                        themeApply();
                        return true;
                    }
                //<<
                //!

                return true;
            }
            //!

            // TODO: This may need to be removed.
                if (resize_mode_ && token == "<Esc>")
                {
                    resize_mode_ = false;
                    refresh();
                    return true;
                }

                if (resize_mode_)
                {
                    if (token == "h" || token == "H")
                    {
                        resizeFocused(-1, 0);
                        return true;
                    }
                    if (token == "l" || token == "L")
                    {
                        resizeFocused(1, 0);
                        return true;
                    }
                    if (token == "k" || token == "K")
                    {
                        resizeFocused(0, -1);
                        return true;
                    }
                    if (token == "j" || token == "J")
                    {
                        resizeFocused(0, 1);
                        return true;
                    }
                    if (token == "=")
                    {
                        resizeEqual();
                        return true;
                    }
                }
            // End resize mode

            /*>
                Multiple Key Timers
            */
            //>>
                const auto now = std::chrono::steady_clock::now();

                if (!pending_.empty() && now - pending_time_ > std::chrono::milliseconds(1200))
                {
                    clearPending();
                }

                if (!pending_.empty())
                {
                    const std::string sequence = pending_ + token;

                    if (const Binding* sequenceBinding = config_.findBinding(mode_, sequence))
                    {
                        clearPending();
                        runCommand(sequenceBinding->command.action,
                        sequenceBinding->command.args);
                        return true;
                    }

                    if (config_.hasPrefix(mode_, sequence))
                    {
                        pending_ = sequence;
                        pending_time_ = now;
                        refresh();
                        return true;
                    }

                    clearPending();
                }

                const Binding* binding = config_.findBinding(mode_, token);

                if (binding != nullptr)
                {
                    clearPending();
                    runCommand(binding->command.action, binding->command.args);
                    return true;
                }
            //<<
            //!

            /*>
                Insert Keys
            */
            //>>
                if (mode_ == Mode::Insert)
                {
                    clearPending();
                    if (auto pane = workspace_.focusedPane())
                    {
                        pane->write(token == "<CR>" ? "\r" : raw);
                    }
                    return true;
                }
            //<<
            //!

            /*>
                Key Bindings Wrap Up
            */
            //>>
                const std::string sequence = token;
                binding = config_.findBinding(mode_, sequence);

                if (binding != nullptr) {
                    clearPending();
                    runCommand(binding->command.action, binding->command.args);
                    return true;
                }

                if (config_.hasPrefix(mode_, sequence))
                {
                    pending_ = sequence;
                    pending_time_ = now;
                    refresh();
                    return true;
                }

                clearPending();
                statusMessage("unbound key: " + sequence);
            //<<
            //!

            return true;
        }
        //!

        /*!
            Handle the Mouse

            !_method
        */
        bool App::handleMouse(ftxui::Event event) {
            const auto mouse = event.mouse();

            for (const auto& entry : renderer_.paneRects())
            {
                if (!entry.pane || !entry.border.contains(mouse.x, mouse.y)) continue;
                workspace_.setFocus(entry.pane->id());

                if (mouse.button == ftxui::Mouse::WheelUp || mouse.button == ftxui::Mouse::WheelDown)
                {
                    scroll(mouse.button == ftxui::Mouse::WheelUp ? -3 : 3);
                    return true;
                }

                if (mouse.button == ftxui::Mouse::Left)
                {
                    if (mode_ != Mode::Visual) setMode(Mode::Visual);

                    selecting_ = true;

                    {
                        std::lock_guard<std::mutex> lock(entry.pane->mutex());
                        Buffer& buffer = entry.pane->buffer();
                        const int x = std::clamp(mouse.x - entry.inner.x, 0, buffer.columns() - 1);
                        const int y = std::clamp(
                            mouse.y - entry.inner.y +
                            buffer.visibleStart(),
                            0,
                            std::max
                            (
                                0, static_cast<int>(
                                buffer.lines().size()) -
                                1
                            )
                        );
                        buffer.setAnchor({x, y});
                        buffer.setNavigation({x, y});
                    }
                    refresh();
                    return true;
                }
                return true;
            }
            return false;
        }
        //!
    //!

    /*!
        App Methods
    */
        /*!
            Quit

            !_method
        */
        void App::quit()
        {
            if (screen_ != nullptr) screen_->Exit();
        }
        //!

        /*!
            Run Command

            !_method
        */
        void App::runCommand(const std::string& name, const std::vector<std::string>& args)
        {
            for (const auto& command : config_.resolve(name))
            {
                if (command.action == name && command.args == args && config_.resolve(name).size() == 1)
                {
                    ActionRegistry::instance().execute(name, *this, args);
                    return;
                }

                runCommand(command.action, command.args);
            }
        }
        //!

        /*!
            Refresh

            !_method
        */
        void App::refresh()
        {
            refresh_pending_.store(true, std::memory_order_relaxed);
        }
        //!

        /*!
            Status Message

            !_method
        */
        void App::statusMessage(std::string message)
        {
            {
                std::lock_guard<std::mutex> lock(message_mutex_);
                message_ = std::move(message);
                message_time_ = std::chrono::steady_clock::now();
            }
            refresh();
        }
        //!

        /*!
            Status Message String

            !_method
        */
        std::string App::statusMessage() const
        {
            std::lock_guard<std::mutex> lock(message_mutex_);
            if (!message_.empty() && std::chrono::steady_clock::now() - message_time_ > std::chrono::seconds(5))
            {
                const_cast<App*>(this)->message_.clear();
            }
            return message_;
        }
        //!

        /*!
            Refresh Loop

            !_method
        */
        void App::refreshLoop()
        {
            constexpr auto kFrameInterval = std::chrono::milliseconds(16);
            auto last_clock_tick = std::chrono::steady_clock::now();

            while (refresh_running_.load(std::memory_order_relaxed))
            {
                std::this_thread::sleep_for(kFrameInterval);
                const auto now = std::chrono::steady_clock::now();

                if ((clock_active_.load(std::memory_order_relaxed) ||
                     clock_pane_visible_.load(std::memory_order_relaxed)) &&
                    now - last_clock_tick >= std::chrono::seconds(1))
                {
                    refresh_pending_.store(true, std::memory_order_relaxed);
                    last_clock_tick = now;
                }

                if (refresh_pending_.exchange(false, std::memory_order_relaxed) && screen_ != nullptr)
                {
                    screen_->PostEvent(ftxui::Event::Special(kRefreshToken));
                }
            }
        }
        //!

        /*!
            Clear Pending

            !_method
        */
        void App::clearPending() {
            pending_.clear();
        }
        //!
    //!

    /*!
        Mode Switching
    */
        /*!
            Set the Mode

            !_method
        */
        void App::setMode(Mode mode)
        {
            if (mode_ == mode) return;

            if (mode != Mode::Visual && selecting_)
            {
                selecting_ = false;

                if (auto pane = workspace_.focusedPane())
                {
                    std::lock_guard<std::mutex> lock(pane->mutex());
                    pane->buffer().clearSelection();
                }
            }

            mode_ = mode;
            clearPending();
            last_escape_time_ = {};

            if (mode == Mode::Insert)
            {
                if (auto pane = workspace_.focusedPane())
                {
                    std::lock_guard<std::mutex> lock(pane->mutex());
                    pane->buffer().scrollToBottom();
                }
            }
            refresh();
        }
        //!

        /*!
            Enter Normal Mode

            !_method
        */
        void App::enterNormal(bool home, bool end)
        {
            setMode(Mode::Insert);

            if (auto pane = workspace_.focusedPane())
            {
                std::lock_guard<std::mutex> lock(pane->mutex());

                if (home) pane->write("\x1B[H");
                if (end) pane->write("\x1B[F");
            }
        }
        //!

        /*!
            Enter Visual Mode

            !_method
        */
        void App::enterVisual()
        {
            selecting_ = false;

            if (auto pane = workspace_.focusedPane())
            {
                std::lock_guard<std::mutex> lock(pane->mutex());
                pane->buffer().clearSelection();
            }

            setMode(Mode::Visual);
        }
        //!

        /*!
            Exit Visual Mode

            !_method
        */
        void App::exitVisual() {
            if (selecting_)
            {
                selecting_ = false;
                if (auto pane = workspace_.focusedPane())
                {
                    std::lock_guard<std::mutex> lock(pane->mutex());
                    pane->buffer().clearSelection();
                }
                refresh();
                return;
            }

            setMode(Mode::Normal);
        }
        //!
    //!

    /*!
        Pane Handling
    */
        /*!
            Split Current Pane

            !_method
        */
        void App::splitFocused(bool vertical)
        {
            auto pane = workspace_.focusedPane();
            int columns = 80;
            int rows = 24;

            if (pane)
            {
                std::lock_guard<std::mutex> lock(pane->mutex());
                columns = std::max(1, pane->buffer().columns());
                rows = std::max(1, pane->buffer().rows());
            }

            workspace_.splitFocused(vertical, columns, rows);
            zoom_ = false;

            refresh();
        }
        //!

        /*!
            Close Current Pane

            !_method
        */
        void App::closePane()
        {
            auto pane = workspace_.focusedPane();
            workspace_.closePane(pane->buffer().columns(), pane->buffer().rows());
            zoom_ = false;
            refresh();
        }
        //!

        /*!
            Resize Focused Pane

            !_method
        */
        void App::resizeFocused(int dx, int dy, int amount) {
            auto pane = workspace_.focusedPane();

            if (!pane || zoom_ || (dx == 0 && dy == 0)) return;
            const SplitKind kind = dx != 0 ? SplitKind::SideBySide : SplitKind::Stacked;
            const NodePtr split =
            findResizeSplit(workspace_.active().root, pane->id(), kind);

            if (!split) return;

            const int step = amount != 0 ? amount : config_.settings.resize_step;
            const double delta = std::clamp(step, -100, 100) / 100.0;
            const int direction = dx != 0 ? dx : dy;
            split->ratio = std::clamp(split->ratio + direction * delta, 0.05, 0.95);

            refresh();
        }
        //!

        /*!
            Equal Size All Panes

            !_method
        */
        void App::resizeEqual()
        {
            forEachSplit(workspace_.active().root, [](const NodePtr& node) { node->ratio = 0.5; });
            refresh();
        }
        //!

        /*!
            Scroll Pane

            !_method
        */
        void App::scroll(int delta)
        {
            auto pane = workspace_.focusedPane();

            if (!pane) return;

            std::lock_guard<std::mutex> lock(pane->mutex());
            pane->buffer().scrollBy(delta);

            refresh();
        }
        //!

        /*!
            Scroll To Edge

            !_method
        */
        void App::scrollToEdge(bool top)
        {
            auto pane = workspace_.focusedPane();

            if (!pane) return;

            std::lock_guard<std::mutex> lock(pane->mutex());
            if (top) pane->buffer().scrollToTop();
            else pane->buffer().scrollToBottom();

            refresh();
        }
        //!

        /*!
            Toggle Zoom

            !_method
        */
        void App::toggleZoom()
        {
            zoom_ = !zoom_;
            refresh();
        }
        //!

        /*!
            Deprecated: Toggle Resize Mode

            !_method
        */
        void App::toggleResizeMode()
        {
            resize_mode_ = !resize_mode_;
            refresh();
        }
        //!

        /*!
            Toggle the Clock

            !_method
        */
        void App::toggleClock()
        {
            if (clock_active_)
            {
                closeClock();
                return;
            }

            if (auto pane = workspace_.focusedPane())
            {
                clock_pane_id_ = pane->id();
                clock_active_.store(true, std::memory_order_relaxed);
                refresh();
            }
        }
        //!

        /*!
            Close the Clock

            !_method
        */
        void App::closeClock()
        {
            clock_active_.store(false, std::memory_order_relaxed);
            clock_pane_id_ = -1;
            refresh();
        }
        //!

        /*!
            Split Window

            !_method
        */
        void App::splitWindow(bool vertical)
        {
            auto pane = workspace_.focusedPane();
            int columns = 80;
            int rows = 24;

            if (pane)
            {
                std::lock_guard<std::mutex> lock(pane->mutex());
                columns = std::max(1, pane->buffer().columns());
                rows = std::max(1, pane->buffer().rows());
            }

            workspace_.splitWindow(vertical, columns, rows);
            zoom_ = false;

            refresh();
        }
        //!

        /*!
            Move Navigation

            !_method
        */
        void App::moveNavigation(int dx, int dy)
        {
            auto pane = workspace_.focusedPane();
            
            if (!pane) return;

            std::lock_guard<std::mutex> lock(pane->mutex());
            pane->buffer().moveNavigation(dx, dy);

            refresh();
        }
        //!

        namespace
        {
            enum class CharClass { Space, Word, Punct };

            CharClass charClass(const std::string& text)
            {
                if (text.empty()) return CharClass::Space;
                const unsigned char c = static_cast<unsigned char>(text[0]);
                if (c <= ' ' || text == " ") return CharClass::Space;
                if (std::isalnum(c) != 0 || c == '_') return CharClass::Word;
                return CharClass::Punct;
            }

            const Cell& cellAt(const Buffer& buffer, int x, int y)
            {
                static const Cell blank;
                if (y < 0 || y >= static_cast<int>(buffer.lines().size())) return blank;
                const auto& line = buffer.lines()[static_cast<std::size_t>(y)];
                if (x < 0 || x >= static_cast<int>(line.size())) return blank;
                return line[static_cast<std::size_t>(x)];
            }

            int lineLastUsed(const Buffer& buffer, int y)
            {
                if (y < 0 || y >= static_cast<int>(buffer.lines().size())) return 0;
                const auto& line = buffer.lines()[static_cast<std::size_t>(y)];
                int last = 0;
                for (int x = 0; x < static_cast<int>(line.size()); ++x)
                {
                    const auto& cell = line[static_cast<std::size_t>(x)];
                    if (!cell.text.empty() && cell.text != " ") last = x;
                }
                return last;
            }

            void stepForward(const Buffer& buffer, int& x, int& y, int /*start*/, int end)
            {
                if (y > end) return;
                const int last = std::max(lineLastUsed(buffer, y), buffer.columns() - 1);
                if (x < last)
                {
                    ++x;
                    return;
                }
                if (y < end)
                {
                    ++y;
                    x = 0;
                }
            }

            void stepBackward(const Buffer& buffer, int& x, int& y, int start, int end)
            {
                (void)end;
                if (y < start) return;
                if (x > 0)
                {
                    --x;
                    return;
                }
                if (y > start)
                {
                    --y;
                    x = std::max(lineLastUsed(buffer, y), 0);
                }
            }

            bool atEnd(const Buffer& buffer, int x, int y, int /*start*/, int end)
            {
                if (y > end) return true;
                if (y < end) return false;
                return x >= std::max(lineLastUsed(buffer, y), buffer.columns() - 1);
            }

            bool atStart(int x, int y, int start)
            {
                return y < start || (y == start && x <= 0);
            }
        }

        void App::moveNavigationWord(int direction) {
            auto pane = workspace_.focusedPane();
            if (!pane) return;
            std::lock_guard<std::mutex> lock(pane->mutex());
            Buffer& buffer = pane->buffer();
            const int start = buffer.visibleStart();
            const int end = std::min(static_cast<int>(buffer.lines().size()) - 1, start + buffer.rows() - 1);
            int y = std::clamp(buffer.navigation().y, start, std::max(start, end));
            int x = std::clamp(buffer.navigation().x, 0, std::max(0, buffer.columns() - 1));

            if (direction > 0)
            {
                const CharClass initial = charClass(cellAt(buffer, x, y).text);
                if (initial != CharClass::Space)
                {
                    while (!atEnd(buffer, x, y, start, end) && charClass(cellAt(buffer, x, y).text) == initial)
                        stepForward(buffer, x, y, start, end);
                }
                while (!atEnd(buffer, x, y, start, end) && charClass(cellAt(buffer, x, y).text) == CharClass::Space)
                    stepForward(buffer, x, y, start, end);
            }
            else
            {
                if (atStart(x, y, start))
                {
                    refresh();
                    return;
                }
                stepBackward(buffer, x, y, start, end);
                while (!atStart(x, y, start) && charClass(cellAt(buffer, x, y).text) == CharClass::Space)
                    stepBackward(buffer, x, y, start, end);
                const CharClass target = charClass(cellAt(buffer, x, y).text);
                if (target != CharClass::Space)
                {
                    while (true)
                    {
                        if (x == 0)
                        {
                            if (y <= start) break;
                            const int prevY = y - 1;
                            const int prevX = std::max(lineLastUsed(buffer, prevY), 0);
                            if (charClass(cellAt(buffer, prevX, prevY).text) != target) break;
                            y = prevY;
                            x = prevX;
                            continue;
                        }
                        if (charClass(cellAt(buffer, x - 1, y).text) != target) break;
                        --x;
                    }
                }
            }

            buffer.setNavigation({std::clamp(x, 0, buffer.columns() - 1), std::clamp(y, start, std::max(start, end))});
            refresh();
        }

        void App::moveNavigationWordEnd() {
            auto pane = workspace_.focusedPane();
            if (!pane) return;
            std::lock_guard<std::mutex> lock(pane->mutex());
            Buffer& buffer = pane->buffer();
            const int start = buffer.visibleStart();
            const int end = std::min(static_cast<int>(buffer.lines().size()) - 1, start + buffer.rows() - 1);
            int y = std::clamp(buffer.navigation().y, start, std::max(start, end));
            int x = std::clamp(buffer.navigation().x, 0, std::max(0, buffer.columns() - 1));

            if (!atEnd(buffer, x, y, start, end)) stepForward(buffer, x, y, start, end);
            while (!atEnd(buffer, x, y, start, end) && charClass(cellAt(buffer, x, y).text) == CharClass::Space)
                stepForward(buffer, x, y, start, end);

            const CharClass target = charClass(cellAt(buffer, x, y).text);
            if (target != CharClass::Space)
            {
                while (!atEnd(buffer, x, y, start, end))
                {
                    int nx = x;
                    int ny = y;
                    stepForward(buffer, nx, ny, start, end);
                    if (nx == x && ny == y) break;
                    if (charClass(cellAt(buffer, nx, ny).text) != target) break;
                    x = nx;
                    y = ny;
                }
            }

            buffer.setNavigation({std::clamp(x, 0, buffer.columns() - 1), std::clamp(y, start, std::max(start, end))});
            refresh();
        }

        /*!
            Move Navigation Edge

            !_method
        */
        void App::moveNavigationEdge(bool top, bool line)
        {
            auto pane = workspace_.focusedPane();
            if (!pane) return;

            std::lock_guard<std::mutex> lock(pane->mutex());
            Buffer& buffer = pane->buffer();
            const int start = buffer.visibleStart();
            const int end = std::min(static_cast<int>(buffer.lines().size()) - 1,
            start + buffer.rows() - 1);
            Pos position = buffer.navigation();

            if (line)
            {
                position.x = top ? 0 : buffer.columns() - 1;
            }
            else
            {
                position.y = top ? start : end;
            }

            buffer.setNavigation(position);
            refresh();
        }
        //!

        /*!
            Select Here

            !_method
        */
        void App::selectHere()
        {
            auto pane = workspace_.focusedPane();
            if (!pane) return;

            std::lock_guard<std::mutex> lock(pane->mutex());
            pane->buffer().setAnchor(pane->buffer().navigation());

            refresh();
        }
        //!

        /*!
            Send Keys

            !_method
        */
        void App::sendKeys(const std::string& data)
        {
            if (auto pane = workspace_.focusedPane()) pane->write(unescapeKeys(data));
        }
        //!
    //!

    /*!
        Focus Handling
    */
        /*!
            Pane Id In Direction

            Finds the nearest pane in the requested direction using the same
            geometry as directional focus. Returns -1 if there is no such pane.

            !_method
        */
        int App::paneIdInDirection(int dx, int dy) const
        {
            auto pane = workspace_.focusedPane();

            if (!pane) return -1;

            const auto currentRect = renderer_.rectFor(pane->id());

            if (!currentRect) return -1;

            const int cx = currentRect->x + currentRect->width / 2;
            const int cy = currentRect->y + currentRect->height / 2;
            int bestDistance = std::numeric_limits<int>::max();
            int bestId = -1;

            for (const auto& entry : renderer_.paneRects())
            {
                if (!entry.pane || entry.pane->id() == pane->id()) continue;
                const int x = entry.inner.x + entry.inner.width / 2;
                const int y = entry.inner.y + entry.inner.height / 2;
                if (dx > 0 && x <= cx) continue;
                if (dx < 0 && x >= cx) continue;
                if (dy > 0 && y <= cy) continue;
                if (dy < 0 && y >= cy) continue;
                const int distance = std::abs(x - cx) + std::abs(y - cy);

                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    bestId = entry.pane->id();
                }
            }

            return bestId;
        }
        //!

        /*!
            Directional Pane Focus

            !_method
        */
        void App::focusDirection(int dx, int dy)
        {
            auto pane = workspace_.focusedPane();

            if (!pane) return;

            if (!renderer_.rectFor(pane->id()))
            {
                workspace_.focusNextPane();
                refresh();
                return;
            }

            const int bestId = paneIdInDirection(dx, dy);
            if (bestId >= 0) workspace_.setFocus(bestId);

            refresh();
        }
        //!

        /*!
            Directional Pane Swap

            Swaps the focused pane with the nearest pane in the requested
            direction. Focus stays on the moved pane so a direction can be
            pressed repeatedly to keep moving it.

            !_method
        */
        void App::swapDirection(int dx, int dy)
        {
            auto pane = workspace_.focusedPane();

            if (!pane) return;

            const int neighborId = paneIdInDirection(dx, dy);

            if (neighborId < 0) return;

            workspace_.swapPanes(pane->id(), neighborId);

            const auto size = ftxui::Terminal::Size();
            renderer_.computeLayout(std::max(10, size.dimx), std::max(4, size.dimy));
            refresh();
        }
        //!

        /*!
            Focus Next Pane

            !_method
        */
        void App::focusNext()
        {
            workspace_.focusNextPane();
            refresh();
        }
        //!

        /*!
            Focus Previous Pane

            !_method
        */
        void App::focusPrevious()
        {
            workspace_.focusPreviousPane();
            refresh();
        }
        //!
    //!

    /*!
        Selection Handling
    */
        /*!
            Start Selection

            !_method
        */
        void App::startSelection()
        {
            if (mode_ != Mode::Visual) return;

            if (selecting_)
            {
                selecting_ = false;
                if (auto pane = workspace_.focusedPane())
                {
                    std::lock_guard<std::mutex> lock(pane->mutex());
                    pane->buffer().clearSelection();
                }
                refresh();
                return;
            }

            if (auto pane = workspace_.focusedPane())
            {
                std::lock_guard<std::mutex> lock(pane->mutex());
                pane->buffer().setAnchor(pane->buffer().navigation());
            }

            selecting_ = true;
            refresh();
        }
        //!

        /*!
            Yank

            !_method
        */
        void App::yank(bool wholeLine) {
            auto pane = workspace_.focusedPane();
            if (!pane) return;

            std::string text;
            {
                std::lock_guard<std::mutex> lock(pane->mutex());
                Buffer& buffer = pane->buffer();

                if (!wholeLine) text = buffer.selectedText();

                if (text.empty() && buffer.navigation().y >= 0 && buffer.navigation().y < static_cast<int>(buffer.lines().size()))
                {
                    for (const auto& cell : buffer.lines()[static_cast<std::size_t>(buffer.navigation().y)])
                    {
                        text += cell.text;
                    }
                }
                buffer.clearSelection();
            }

            while (!text.empty() && text.back() == '\n') text.pop_back();

            clipboard_ = text;
            emitClipboard(clipboard_);
            selecting_ = false;
            setMode(Mode::Normal);
            statusMessage("yanked " + std::to_string(clipboard_.size()) + " bytes");
        }
        //!

        /*!
            Open Pane In Editor

            !_method
        */
        void App::openPaneInEditor()
        {
            auto pane = workspace_.focusedPane();
            if (!pane) return;

            std::string content;
            {
                std::lock_guard<std::mutex> lock(pane->mutex());
                const auto& lines = pane->buffer().lines();
                for (std::size_t i = 0; i < lines.size(); ++i)
                {
                    std::string line;
                    for (const auto& cell : lines[i]) line += cell.text;
                    while (!line.empty() && (line.back() == ' ' || line.back() == '\0')) line.pop_back();
                    content += line;
                    if (i + 1 < lines.size()) content += '\n';
                }
            }
            while (!content.empty() && content.back() == '\n') content.pop_back();

            const auto temp = std::filesystem::temp_directory_path() / "nexyth-pane.txt";
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                if (!out)
                {
                    statusMessage("failed to write pane buffer");
                    return;
                }
                out << content;
            }

            std::string editor;
#ifdef _WIN32
            editor = "notepad";
#else
            if (const char* v = std::getenv("VISUAL"); v && *v) editor = v;
            else if (const char* e = std::getenv("EDITOR"); e && *e) editor = e;
            else editor = "vi";
#endif
            const std::string path = temp.string();
            std::string command = editor + " \"" + path + "\"";

            if (screen_)
            {
                screen_->WithRestoredIO([&]() {
                    const int rc = std::system(command.c_str());
                    (void)rc;
                });
            }
            else
            {
                const int rc = std::system(command.c_str());
                (void)rc;
            }

            refresh();
            statusMessage("opened pane in " + editor);
        }
        //!

        /*!
            Paste

            !_method
        */
        void App::paste()
        {
            if (clipboard_.empty())
            {
                statusMessage("clipboard empty");
                return;
            }

            sendKeys("\x1B[200~" + clipboard_ + "\x1B[201~");
            statusMessage("pasted " + std::to_string(clipboard_.size()) + " bytes");
        }
        //!

        /*!
            Emit Clipboard

            !_method
        */
        void App::emitClipboard(const std::string& text)
        {
            const bool inTmux = std::getenv("TMUX") != nullptr;
            if (inTmux) std::cout << "\x1BPtmux;\x1B";

            std::cout << "\x1B]52;c;" << base64Encode(text) << "\a";

            if (inTmux) std::cout << "\x1B\\";

            std::cout << std::flush;
            writeSystemClipboard(text);
        }
        //!
    //!

    /*!
        Help Dialog
    */
        /*!
            Toggle Help

            !_method
        */
        void App::toggleHelp()
        {
            if (overlay_ == Overlay::Help)
            {
                closeOverlay();
                return;
            }

            overlay_ = Overlay::Help;
            help_filter_.clear();
            help_filtering_ = false;
            help_offset_ = 0;
            help_selected_ = 0;
            help_detail_ = false;
            help_detail_title_.clear();
            help_detail_lines_.clear();

            clearPending();
            refresh();
        }
        //!

        /*!
            Close the Overlay

            !_method
        */
        void App::closeOverlay()
        {
            overlay_ = Overlay::None;
            help_detail_ = false;
            help_detail_title_.clear();
            help_detail_lines_.clear();

            clearPending();
            refresh();
        }
        //!

        /*!
            Scroll Help Dialog

            In the binding list this pages through entries. When extended help
            is open it scrolls by line.

            !_method
        */
        void App::helpScroll(int delta)
        {
            const int boxHeight = std::min(30, std::max(8, ftxui::Terminal::Size().dimy - 4));
            const int rows = std::max(0, boxHeight - 3);

            if (help_detail_)
            {
                const int maxOffset = std::max(0, static_cast<int>(help_detail_lines_.size()) - rows);
                const int next = std::clamp(static_cast<int>(help_offset_) + delta, 0, maxOffset);
                help_offset_ = static_cast<std::size_t>(next);
                refresh();
                return;
            }

            const auto entries = helpEntries();
            const int perPage = std::max(1, rows * 2);
            const int pages = std::max(0, (static_cast<int>(entries.size()) + perPage - 1) / perPage - 1);
            const int next = std::clamp(static_cast<int>(help_offset_) + delta, 0, pages);
            help_offset_ = static_cast<std::size_t>(next);

            if (!entries.empty())
            {
                const int first = static_cast<int>(help_offset_) * perPage;
                const int last = std::min(static_cast<int>(entries.size()) - 1,
                first + perPage - 1);
                help_selected_ = static_cast<std::size_t>(std::clamp(static_cast<int>(help_selected_),
                first, last));
            }

            refresh();
        }
        //!

        /*!
            Move the Help Selection

            Moves the highlighted binding one row at a time and scrolls the
            list so the selection stays visible.

            !_method
        */
        void App::helpMove(int delta)
        {
            const auto entries = helpEntries();

            if (entries.empty())
            {
                help_selected_ = 0;
                refresh();
                return;
            }

            const int next = std::clamp(static_cast<int>(help_selected_) + delta, 0,
            static_cast<int>(entries.size()) - 1);
            help_selected_ = static_cast<std::size_t>(next);

            const int boxHeight = std::min(30, std::max(8, ftxui::Terminal::Size().dimy - 4));
            const int rows = std::max(0, boxHeight - 3);
            const int perPage = std::max(1, rows * 2);
            help_offset_ = static_cast<std::size_t>(next / perPage);

            refresh();
        }
        //!

        /*!
            Open Extended Help

            Looks for <mode>_<key>.txt in the config help directory and shows
            it. Keys that use angle brackets are also tried with the brackets
            stripped (for example <C-b>p becomes C-bp).

            !_method
        */
        void App::helpOpenDetail()
        {
            const auto entries = helpEntries();

            if (entries.empty()) return;

            if (help_selected_ >= entries.size()) help_selected_ = entries.size() - 1;

            const HelpEntry& entry = entries[help_selected_];
            std::error_code ec;
            const std::filesystem::path configPath(config_.path);
            const std::vector<std::filesystem::path> directories = {
                configPath.parent_path() / "help",
                std::filesystem::path(executableDir()) / "data" / "help",
                std::filesystem::path(executableDir()) / ".." / "data" / "help",
                std::filesystem::path("config") / "help"
            };

            const std::string token = helpModeToken(entry.mode);
            const std::string keyToken = helpKeyFileToken(entry.key);
            std::vector<std::string> names = {
                token + "_" + keyToken + ".txt",
                token + "_" + sanitizeHelpKey(entry.key) + ".txt",
                token + "_" + entry.key + ".txt"
            };

            const std::string& leader = config_.settings.leader;
            if (!leader.empty() && entry.key.rfind(leader, 0) == 0)
            {
                const std::string rest = entry.key.substr(leader.size());
                const std::string sourceRest = rest.empty() ? "leader" : rest;
                const std::string cmdToken = helpKeyFileToken(sourceRest);
                const std::string cleanRest = sanitizeHelpKey(sourceRest);
                names.push_back(token + "_CMD_" + cmdToken + ".txt");
                names.push_back("CMD_" + cmdToken + ".txt");
                names.push_back(token + "_CMD_" + cleanRest + ".txt");
                names.push_back("CMD_" + cleanRest + ".txt");
            }

            std::filesystem::path found;

            for (const auto& directory : directories)
            {
                for (const auto& name : names)
                {
                    const auto candidate = directory / name;

                    if (std::filesystem::is_regular_file(candidate, ec))
                    {
                        found = candidate;
                        break;
                    }
                }

                if (!found.empty()) break;
            }

            if (found.empty())
            {
                statusMessage("no extended help for " + entry.key);
                return;
            }

            std::ifstream input(found);

            if (!input)
            {
                statusMessage("could not read " + found.string());
                return;
            }

            std::vector<std::string> raw;
            std::string line;

            while (std::getline(input, line))
            {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                raw.push_back(line);
            }

            if (raw.empty()) raw.emplace_back("(extended help is empty)");

            const int boxWidth = std::min(96, std::max(20, ftxui::Terminal::Size().dimx - 6));
            help_detail_lines_ = wrapHelpLines(raw, std::max(1, boxWidth - 2));
            help_detail_title_ = entry.display + "  " + entry.action;
            help_detail_ = true;
            help_offset_ = 0;

            refresh();
        }
        //!

        /*!
            Close Extended Help

            !_method
        */
        void App::helpCloseDetail()
        {
            help_detail_ = false;
            help_detail_title_.clear();
            help_detail_lines_.clear();

            const int boxHeight = std::min(30, std::max(8, ftxui::Terminal::Size().dimy - 4));
            const int rows = std::max(0, boxHeight - 3);
            const int perPage = std::max(1, rows * 2);
            help_offset_ = help_selected_ / static_cast<std::size_t>(perPage);
            refresh();
        }
        //!

        /*!
            Help Filter: Type Character

            !_method
        */
        void App::appendHelpFilter(char character)
        {
            help_filtering_ = true;
            help_filter_ += character;
            help_offset_ = 0;
            help_selected_ = 0;
            refresh();
        }
        //!

        /*!
            Help Filter: Remove Character

            !_method
        */
        void App::backspaceHelpFilter()
        {
            if (help_filtering_ && !help_filter_.empty())
            {
                help_filter_.pop_back();
                help_offset_ = 0;
                help_selected_ = 0;
                refresh();
            }
        }
        //!

        /*!
            Help Entries

            !_method
        */
        std::vector<HelpEntry> App::helpEntries() const
        {
            const Mode modes[] = {Mode::Normal, Mode::Insert, Mode::Visual};

            std::vector<HelpEntry> result;

            for (Mode mode : modes)
            {
                std::string label = modeName(mode);
                label += std::string(6 - label.size(), ' ');

                for (auto binding : config_.listBindings(mode))
                {
                    const std::string rawKey = binding.first;
                    std::string shownKey = rawKey;
                    if (binding.second == "plex" &&
                        ((mode == Mode::Normal && rawKey == "<Esc>") ||
                         (mode == Mode::Insert && rawKey == "<C-Esc>")))
                        shownKey = "<Esc> <Esc>";

                    HelpEntry entry;
                    entry.mode = mode;
                    entry.key = rawKey;
                    entry.display = label + "  " + shownKey;
                    entry.action = binding.second;

                    if (help_filtering_ && !help_filter_.empty())
                    {
                        const std::string rawText = label + " " + rawKey + " " + entry.action;
                        const std::string shownText = entry.display + " " + entry.action;
                        if (!containsInsensitive(shownText, help_filter_) &&
                            !containsInsensitive(rawText, help_filter_))
                            continue;
                    }

                    result.push_back(std::move(entry));
                }
            }
            return result;
        }
        //!
    //!

    /*!
        Tabs Handling
    */
        /*!
            Toggle Tabs

            !_method
        */
        void App::toggleTabs()
        {
            overlay_ = overlay_ == Overlay::Tabs ? Overlay::None : Overlay::Tabs;
            clearPending();
            refresh();
        }
        //!

        /*!
            Renaming Tabs
        */
            /*!
                Show the Rename Dialog

                !_method
            */
            void App::startRenameTab()
            {
                overlay_ = Overlay::Rename;
                rename_buffer_ = workspace_.active().name;
                clearPending();
                refresh();
            }
            //!

            /*!
                Rename: Add Character

                !_method
            */
            void App::appendRenameChar(char character)
            {
                rename_buffer_ += character;
                refresh();
            }
            //!

            /*!
                Rename: Remove Character

                !_method
            */
            void App::backspaceRenameChar()
            {
                if (!rename_buffer_.empty()) rename_buffer_.pop_back();
                refresh();
            }
            //!

            /*!
                Apply the Rename

                !_method
            */
            void App::renameTabApply()
            {
                if (rename_buffer_.empty()) rename_buffer_ = "shell";

                workspace_.setTabName(rename_buffer_);
                overlay_ = Overlay::None;
                rename_buffer_.clear();

                refresh();
            }
            //!

            /*!
                Cancel Rename

                !_method
            */
            void App::renameTabCancel()
            {
                overlay_ = Overlay::None;
                rename_buffer_.clear();
                refresh();
            }
            //!
        //!

        /*!
            Saved Layouts
        */
            /*!
                Reset to the Initial Layout

                !_method
            */
            void App::resetLayout()
            {
                int columns = 80;
                int rows = 24;

                if (auto pane = workspace_.focusedPane())
                {
                    std::lock_guard<std::mutex> lock(pane->mutex());
                    columns = std::max(1, pane->buffer().columns());
                    rows = std::max(1, pane->buffer().rows());
                }

                workspace_.reset(columns, rows);

                zoom_ = false;
                resize_mode_ = false;
                selecting_ = false;
                clock_active_.store(false, std::memory_order_relaxed);
                clock_pane_id_ = -1;
                clearPending();
                statusMessage("layout reset to initial state");
            }
            //!

            /*!
                Pane Startup Command
            */
                /*!
                    Show the Pane Command Dialog

                    !_method
                */
                void App::startPaneCommand()
                {
                    auto pane = workspace_.focusedPane();

                    if (!pane)
                    {
                        statusMessage("no focused pane");
                        return;
                    }

                    pane_command_buffer_ = pane->startupCommand();
                    overlay_ = Overlay::PaneCommand;
                    clearPending();
                    refresh();
                }
                //!

                /*!
                    Pane Command: Add Character

                    !_method
                */
                void App::appendPaneCommandChar(char character)
                {
                    if (pane_command_buffer_.size() < 4000) pane_command_buffer_ += character;
                    refresh();
                }
                //!

                /*!
                    Pane Command: Add Newline

                    !_method
                */
                void App::newlinePaneCommand()
                {
                    if (pane_command_buffer_.size() < 4000) pane_command_buffer_ += '\n';
                    refresh();
                }
                //!

                /*!
                    Pane Command: Remove Character

                    !_method
                */
                void App::backspacePaneCommand()
                {
                    if (!pane_command_buffer_.empty()) pane_command_buffer_.pop_back();
                    refresh();
                }
                //!

                /*!
                    Apply the Pane Command

                    !_method
                */
                void App::paneCommandApply()
                {
                    std::string command = pane_command_buffer_;

                    while (!command.empty() &&
                           (command.back() == '\n' || command.back() == '\r'))
                    {
                        command.pop_back();
                    }

                    if (auto pane = workspace_.focusedPane())
                    {
                        pane->setStartupCommand(command);
                    }

                    overlay_ = Overlay::None;
                    pane_command_buffer_.clear();

                    statusMessage(command.empty()
                    ? "pane startup command cleared"
                    : "pane startup command set (fires when the pane is recreated)");
                }
                //!

                /*!
                    Cancel the Pane Command

                    !_method
                */
                void App::paneCommandCancel()
                {
                    overlay_ = Overlay::None;
                    pane_command_buffer_.clear();
                    refresh();
                }
                //!
            //!

            /*!
                Show the Save Layout Dialog

                !_method
            */
            void App::startLayoutSave()
            {
                std::string error;
                layout_names_ = LayoutStore::list(error);

                overlay_ = Overlay::LayoutSave;
                layout_buffer_.clear();
                layout_index_ = 0;
                layout_save_selected_ = false;
                clearPending();

                if (!error.empty()) statusMessage("layout list failed: " + error);
                else refresh();
            }
            //!

            /*!
                Save Layout: Add Character

                !_method
            */
            void App::appendLayoutChar(char character)
            {
                if (layout_buffer_.size() < 120) layout_buffer_ += character;
                layout_save_selected_ = false;
                layout_index_ = 0;
                refresh();
            }
            //!

            /*!
                Save Layout: Remove Character

                !_method
            */
            void App::backspaceLayoutChar()
            {
                if (!layout_buffer_.empty()) layout_buffer_.pop_back();
                layout_save_selected_ = false;
                layout_index_ = 0;
                refresh();
            }
            //!

            /*!
                Save Layout: Select Next Layout

                !_method
            */
            void App::layoutSaveNext()
            {
                const auto names = filteredLayoutSaveNames();
                if (names.empty()) return;

                if (!layout_save_selected_)
                {
                    layout_save_selected_ = true;
                    layout_index_ = 0;
                }
                else
                {
                    layout_index_ = (layout_index_ + 1) % names.size();
                }

                refresh();
            }
            //!

            /*!
                Save Layout: Select Previous Layout

                !_method
            */
            void App::layoutSavePrevious()
            {
                const auto names = filteredLayoutSaveNames();
                if (names.empty()) return;

                if (!layout_save_selected_)
                {
                    layout_save_selected_ = true;
                    layout_index_ = names.size() - 1;
                }
                else
                {
                    layout_index_ = (layout_index_ + names.size() - 1) % names.size();
                }

                refresh();
            }
            //!

            /*!
                Apply the Layout Save

                !_method
            */
            void App::layoutSaveApply()
            {
                std::string name;

                if (layout_save_selected_)
                {
                    const auto names = filteredLayoutSaveNames();

                    if (!names.empty())
                    {
                        if (layout_index_ >= names.size()) layout_index_ = 0;
                        name = names[layout_index_];
                    }
                }

                if (name.empty()) name = trim(layout_buffer_);

                if (name.empty())
                {
                    statusMessage("layout name is empty");
                    return;
                }

                LayoutSnapshot snapshot = workspace_.snapshot();
                snapshot.name = name;

                std::string error;

                if (!LayoutStore::save(snapshot, error))
                {
                    statusMessage("layout save failed: " + error);
                    return;
                }

                overlay_ = Overlay::None;
                layout_buffer_.clear();
                layout_index_ = 0;
                layout_save_selected_ = false;
                statusMessage("layout saved: " + name + " (processes restart on restore)");
            }
            //!

            /*!
                Cancel the Layout Save

                !_method
            */
            void App::layoutSaveCancel()
            {
                overlay_ = Overlay::None;
                layout_buffer_.clear();
                layout_index_ = 0;
                layout_save_selected_ = false;
                refresh();
            }
            //!

            /*!
                Show or Hide the Layout List

                !_method
            */
            void App::toggleLayoutList()
            {
                if (overlay_ == Overlay::Layouts)
                {
                    layoutListCancel();
                    return;
                }

                std::string error;
                layout_names_ = LayoutStore::list(error);

                if (!error.empty())
                {
                    statusMessage("layout list failed: " + error);
                    return;
                }

                if (layout_names_.empty())
                {
                    statusMessage("no saved layouts");
                    return;
                }

                layout_index_ = 0;
                layout_filter_.clear();
                layout_filtering_ = false;
                overlay_ = Overlay::Layouts;
                clearPending();
                refresh();
            }
            //!

            /*!
                Layout List: Move Down

                !_method
            */
            void App::layoutListNext()
            {
                const auto names = filteredLayoutNames();
                if (names.empty()) return;

                layout_index_ = (layout_index_ + 1) % names.size();
                refresh();
            }
            //!

            /*!
                Layout List: Move Up

                !_method
            */
            void App::layoutListPrevious()
            {
                const auto names = filteredLayoutNames();
                if (names.empty()) return;

                layout_index_ = (layout_index_ + names.size() - 1) % names.size();
                refresh();
            }
            //!

            /*!
                Apply the Selected Layout

                !_method
            */
            void App::layoutListApply()
            {
                const auto names = filteredLayoutNames();
                if (names.empty()) return;

                if (layout_index_ >= names.size()) layout_index_ = 0;

                const std::string name = names[layout_index_];
                LayoutSnapshot snapshot;
                std::string error;

                if (!LayoutStore::load(name, snapshot, error))
                {
                    statusMessage("layout load failed: " + error);
                    layoutListCancel();
                    return;
                }

                const auto terminal = ftxui::Terminal::Size();
                const auto& settings = config_.settings;
                const int width = std::max(10, terminal.dimx);
                const int height = std::max(4, terminal.dimy);
                const int top = settings.tabbar ? 1 : 0;
                const int bottom = settings.statusline ? 1 : 0;
                const int contentHeight = std::max(1, height - top - bottom);

                workspace_.restore(snapshot, width, contentHeight);
                zoom_ = false;
                clock_active_.store(false, std::memory_order_relaxed);
                clock_pane_id_ = -1;

                overlay_ = Overlay::None;
                layout_names_.clear();
                layout_index_ = 0;
                layout_filter_.clear();
                layout_filtering_ = false;
                statusMessage("layout restored: " + name);
            }
            //!

            /*!
                Delete the Selected Layout

                !_method
            */
            void App::layoutListDelete()
            {
                const auto names = filteredLayoutNames();
                if (names.empty()) return;

                if (layout_index_ >= names.size()) layout_index_ = 0;

                const std::string name = names[layout_index_];
                std::string error;

                if (!LayoutStore::remove(name, error))
                {
                    statusMessage("layout delete failed: " + error);
                    return;
                }

                layout_names_ = LayoutStore::list(error);

                if (layout_names_.empty())
                {
                    layoutListCancel();
                    statusMessage("layout deleted: " + name + " (no layouts left)");
                    return;
                }

                const auto filtered = filteredLayoutNames();
                layout_index_ = filtered.empty() ? 0 : std::min(layout_index_, filtered.size() - 1);
                statusMessage("layout deleted: " + name);
            }
            //!

            /*!
                Cancel the Layout List

                !_method
            */
            void App::layoutListCancel()
            {
                overlay_ = Overlay::None;
                layout_names_.clear();
                layout_index_ = 0;
                layout_filter_.clear();
                layout_filtering_ = false;
                refresh();
            }
            //!

            /*!
                Layout List Filter
            */

            /*!
                Append to Layout List Filter

                !_method
            */
            void App::appendLayoutFilter(char character)
            {
                if (layout_filter_.size() >= 120) return;

                layout_filtering_ = true;
                layout_filter_ += character;
                layout_index_ = 0;
                refresh();
            }
            //!

            /*!
                Backspace Layout List Filter

                !_method
            */
            void App::backspaceLayoutFilter()
            {
                if (!layout_filtering_ || layout_filter_.empty()) return;

                layout_filter_.pop_back();
                layout_index_ = 0;
                refresh();
            }
            //!

            /*!
                Clear Layout List Filter

                !_method
            */
            void App::clearLayoutFilter()
            {
                if (!layout_filtering_ && layout_filter_.empty()) return;

                layout_filtering_ = false;
                layout_filter_.clear();
                layout_index_ = 0;
                refresh();
            }
            //!

            /*!
                Filtered Layout Names

                !_method
            */
            std::vector<std::string> App::filteredLayoutNames() const
            {
                if (!layout_filtering_ || layout_filter_.empty()) return layout_names_;

                std::vector<std::string> result;
                for (const auto& name : layout_names_)
                {
                    if (containsInsensitive(name, layout_filter_)) result.push_back(name);
                }
                return result;
            }
            //!

            /*!
                Filtered Layout Save Names

                !_method
            */
            std::vector<std::string> App::filteredLayoutSaveNames() const
            {
                const std::string query = trim(layout_buffer_);
                if (query.empty()) return layout_names_;

                std::vector<std::string> result;
                for (const auto& name : layout_names_)
                {
                    if (containsInsensitive(name, query)) result.push_back(name);
                }
                return result;
            }
            //!
        //!

        /*!
            Create a New Tab

            !_method
        */
        void App::newTab()
        {
            workspace_.newTab(80, 24);
            zoom_ = false;
            refresh();
        }
        //!

        /*!
            Close Current Tab

            !_method
        */
        void App::closeTab()
        {
            workspace_.closeTab();
            zoom_ = false;
            refresh();
        }
        //!

        /*!
            Select Tab By Number

            !_method
        */
        void App::selectTab(int oneBased)
        {
            workspace_.selectTab(oneBased);
            zoom_ = false;
            refresh();
        }
        //!

        /*!
            Select Next Tab

            !_method
        */
        void App::nextTab()
        {
            workspace_.selectTab(workspace_.activeIndex() + 2 > workspace_.tabCount() ? 1 : workspace_.activeIndex() + 2);
            refresh();
        }
        //!

        /*!
            Select Previous Tab

            !_method
        */
        void App::previousTab()
        {
            workspace_.selectTab(workspace_.activeIndex() == 0 ? workspace_.tabCount() : workspace_.activeIndex());
            refresh();
        }
        //!
    //!

    /*!
        Theme Handling
    */
        /*!
            Toggle the Themes

            !_method
        */
        void App::toggleThemes()
        {
            if (overlay_ == Overlay::Themes)
            {
                themeCancel();
                return;
            }

            overlay_ = Overlay::Themes;
            theme_index_ = 0;
            clearPending();
            refresh();
        }
        //!

        /*!
            Select Next Theme

            !_method
        */
        void App::themeNext()
        {
            if (config_.themes.empty()) return;

            theme_index_ = (theme_index_ + 1) % config_.themes.size();
            applyTheme(config_.themes[theme_index_]);
        }
        //!

        /*!
            Select Previous Theme

            !_method
        */
        void App::themePrevious()
        {
            if (config_.themes.empty()) return;

            theme_index_ = (theme_index_ + config_.themes.size() - 1) % config_.themes.size();
            applyTheme(config_.themes[theme_index_]);
        }
        //!

        /*!
            Select Theme to Apply

            !_method
        */
        void App::themeApply()
        {
            if (theme_index_ < config_.themes.size())
            {
                applyTheme(config_.themes[theme_index_]);
                Config::saveColorSettings(config_.path, config_.settings);
                statusMessage("theme: " + config_.themes[theme_index_].first);
            }

            overlay_ = Overlay::None;
            refresh();
        }
        //!

        /*!
            Apply Theme

            !_method
        */
        void App::applyTheme(const Theme& theme)
        {
            const Settings& source = theme.second;

            Settings& target = config_.settings;
            target.foreground = source.foreground;
            target.background = source.background;
            target.status_foreground = source.status_foreground;
            target.status_background = source.status_background;
            target.border = source.border;
            target.focused_border = source.focused_border;
            target.selection_background = source.selection_background;

            refresh();
        }
        //!

        /*!
            Cancel Theme Dialog

            !_method
        */
        void App::themeCancel()
        {
            overlay_ = Overlay::None;
            refresh();
        }
        //!
    //!

}
