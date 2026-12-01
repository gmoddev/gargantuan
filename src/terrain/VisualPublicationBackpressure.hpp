#pragma once
#include "terrain/EditCoordinator.hpp"

namespace gargantuan::terrain {
    // These denials are deterministic for an unchanged candidate, old render
    // inventory and resource envelope. Busy permits, allocation failure, stale
    // inputs and cancellation can recover without any capacity revision.
    // Shared process ledger occupancy reports Unavailable; Cohort refers only
    // to an intrinsically impossible or local immutable worker envelope.
    inline bool IsVisualPublicationCapacityDenial(EditStatus Status){
        return Status==EditStatus::RenderBytesExceeded||Status==EditStatus::RenderChunksExceeded||
            Status==EditStatus::ResidentGeometryBytesExceeded||Status==EditStatus::CohortGeometryBytesExceeded;
    }
}
