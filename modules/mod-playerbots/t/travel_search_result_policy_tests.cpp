#include "TravelSearchResultPolicy.h"

#include <cstdlib>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}
}

int main()
{
    using ai::travel_search::Read;
    using ai::travel_search::ReadSearch;
    using Result = std::vector<int>;

    std::string error;
    Result out;

    // Not ready: nothing is read, the job stays valid.
    std::promise<Result> pending;
    std::future<Result> job = pending.get_future();
    Require(ReadSearch(job, out, error) == Read::Pending, "unfinished job is pending");
    Require(job.valid() && out.empty(), "pending job is not consumed");

    // Ready with a value.
    pending.set_value({ 1, 2 });
    Require(ReadSearch(job, out, error) == Read::Done, "finished job is done");
    Require(out.size() == 2 && !job.valid(), "result moved out, job consumed");

    // The job threw: caught, the reason kept, the job consumed.
    std::promise<Result> failing;
    std::future<Result> broken = failing.get_future();
    failing.set_exception(std::make_exception_ptr(std::runtime_error("boom")));
    Require(ReadSearch(broken, out, error) == Read::Failed, "exception is caught");
    Require(error == "boom" && !broken.valid(), "reason kept, job consumed");

    // A non-std exception is caught too.
    std::promise<Result> odd;
    std::future<Result> strange = odd.get_future();
    odd.set_exception(std::make_exception_ptr(42));
    Require(ReadSearch(strange, out, error) == Read::Failed, "non-std exception is caught");
    Require(error == "unknown exception", "reason for a non-std exception");
    return 0;
}
