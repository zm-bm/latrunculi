#pragma once

#if LATRUNCULI_TUNING
#include "search/parameters.hpp"

// Declare before engines and pools so their workers stop before restoration.
class ScopedSearchParameters {
public:
    ScopedSearchParameters()
        : saved(search::parameters) {
        search::parameters = search::default_parameters;
    }
    ~ScopedSearchParameters() { search::parameters = saved; }

    ScopedSearchParameters(const ScopedSearchParameters&) = delete;
    ScopedSearchParameters& operator=(const ScopedSearchParameters&) = delete;

private:
    search::Parameters saved;
};
#endif
