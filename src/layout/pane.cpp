#include "pane.hpp"

#include <chrono>

#include "../utils.hpp"

namespace nexyth
{
    namespace
    {
        bool isClockCommand(const std::string& value)
        {
            return lower(trim(value)) == "[clock]";
        }
    }

    /*!
        Pane Constructor

        !_ctor
    */
    Pane::Pane(int id, std::string command, int columns, int rows, int scrollback, std::function<void(int)> onData, std::string cwd, std::string startupCommand)
        : id_(id), command_(std::move(command)), startup_command_(std::move(startupCommand)), cwd_(std::move(cwd)), buffer_(columns, rows, scrollback), onData_(std::move(onData))
    {
        clock_ = isClockCommand(command_) || isClockCommand(startup_command_);
    }
    //!

    /*!
        Pane Destructor

        !_method

        ----
    */
    //>>
    Pane::~Pane()
    {
        running_ = false;
        if (reader_.joinable()) reader_.join();
    }
    //<<
    //!

    /*!
        Start

        !_method

        ----
    */
    //>>
    void Pane::start()
    {
        if (reader_.joinable()) return;

        if (clock_)
        {
            setTitle("clock");
            return;
        }

        if (!pty_.spawn(command_, buffer_.columns(), buffer_.rows(), cwd_))
        {
            alive_ = false;
            setTitle("[failed]");
            return;
        }

        started_ = std::chrono::steady_clock::now();
        startup_pending_ = !startup_command_.empty();
        reader_ = std::thread([this] { readLoop(); });
    }
    //<<
    //!

    /*!
        Write

        !_method

        ----
    */
    //>>
    void Pane::write(const std::string& data)
    {
        pty_.write(data);
    }
    //<<
    //!


    /*!
        Resize

        !_method
    */
    void Pane::resize(int columns, int rows)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            buffer_.resize(columns, rows);
        }
        pty_.resize(columns, rows);
    }
    //!

    /*!
        Pane Tile

        !_method
    */
    std::string Pane::title() const
    {
        std::lock_guard<std::mutex> lock(title_mutex_);
        return title_.empty() ? command_ : title_;
    }
    //!


    /*!
        Set Title

        !_method
    */
    void Pane::setTitle(std::string title)
    {
        std::lock_guard<std::mutex> lock(title_mutex_);
        title_ = std::move(title);
    }
    //!

    /*!
        Alive Bool

        !_method
    */
    bool Pane::alive() const
    {
        return clock_ || (alive_ && pty_.hasProcess());
    }
    //!

    /*!
        Fire the Startup Command

        Writes each stored line to the pane followed by Enter, matching what
        a user would type after the pane has been created.

        !_method
    */
    void Pane::fireStartupCommand()
    {
        std::string input;
        std::size_t start = 0;

        while (start <= startup_command_.size())
        {
            const std::size_t end = startup_command_.find('\n', start);
            std::string line = startup_command_.substr(start,
            end == std::string::npos ? std::string::npos : end - start);

            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) input += line + "\r";

            if (end == std::string::npos) break;
            start = end + 1;
        }

        if (!input.empty()) pty_.write(input);
    }
    //!

    /*!
        Read Loop

        !_method
    */
    void Pane::readLoop()
    {
        while (running_)
        {
            const std::string data = pty_.readAvailable();

            if (startup_pending_ &&
                (!data.empty() ||
                 std::chrono::steady_clock::now() - started_ > std::chrono::milliseconds(500)))
            {
                if (startup_pending_.exchange(false)) fireStartupCommand();
            }

            if (!data.empty())
            {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    buffer_.feed(data);
                }
                if (onData_) onData_(id_);
            }

            if (!pty_.alive())
            {
                alive_ = false;
                setTitle("[exited]");
                if (onData_) onData_(id_);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }
    //!
}
