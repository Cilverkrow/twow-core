#pragma once

#include <chrono>
#include <exception>
#include <future>
#include <string>

namespace ai::travel_search
{
// twow-repo#784: reading the result of the async destination search ("choose travel target"). Only a ready result is read,
// and an exception of the search job (get() rethrows it on the bot's thread) is caught here instead of leaving the bot
// update. Works on a std::future and on the FutureDestinations wrapper (both have wait_for and get).
enum class Read
{
    Pending,   // not ready: ask again later
    Done,      // result moved into out
    Failed     // the job threw; error holds the reason
};

template <class Job, class Result>
Read ReadSearch(Job& job, Result& out, std::string& error)
{
    if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return Read::Pending;
    try
    {
        out = job.get();
        return Read::Done;
    }
    catch (std::exception const& e)
    {
        error = e.what();
    }
    catch (...)
    {
        error = "unknown exception";
    }
    return Read::Failed;
}
}
