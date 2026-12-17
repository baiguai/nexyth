#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "../terminal/buffer.hpp"
#include "../terminal/pty.hpp"

namespace nexyth
{
    /*!
        Pane Class
    */
    class Pane {
        /*!
            Public Members
        */
        public:
            //>>
            Pane(int id, std::string command, int columns, int rows, int scrollback,
            std::function<void(int)> onData, std::string cwd = "",
            std::string startupCommand = "");
            ~Pane();
            Pane(const Pane&) = delete;
            Pane& operator=(const Pane&) = delete;

            void start();
            void write(const std::string& data);
            void resize(int columns, int rows);
            int id() const { return id_; }
            std::string command() const { return command_; }
            std::string startupCommand() const { return startup_command_; }
            void setStartupCommand(std::string command) { startup_command_ = std::move(command); }
            bool isClock() const { return clock_; }
            std::string cwd() const { return clock_ ? cwd_ : pty_.workingDirectory(); }
            std::string title() const;
            void setTitle(std::string title);
            bool alive() const;
            Buffer& buffer() { return buffer_; }
            std::mutex& mutex() { return mutex_; }
            //<<
        //!

        /*!
            Private Members
        */
        private:
            //>>
            void readLoop();
            void fireStartupCommand();

            int id_ = 0;
            std::string command_;
            std::string startup_command_;
            std::string cwd_;
            Buffer buffer_;
            std::function<void(int)> onData_;
            Pty pty_;
            std::thread reader_;
            std::mutex mutex_;
            mutable std::mutex title_mutex_;
            std::string title_;
            std::atomic<bool> running_{true};
            std::atomic<bool> alive_{true};
            bool clock_ = false;
            std::atomic<bool> startup_pending_{false};
            std::chrono::steady_clock::time_point started_;
            //<<
        //!
    };
    //!
}
