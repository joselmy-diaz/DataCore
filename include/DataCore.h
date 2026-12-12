/**
 * @file DataCore.h
 * @brief Header único de DataCore. Orden de inclusión sin ciclos:
 *        kvalue.h <- arena.h <- obj.h <- structure.h <- shared.h <- buffer.h <- serializer.h
 */
#ifndef DATACORE_H
#define DATACORE_H

#include "logging.h"
#include "dc_hash.h"
#include "kvalue.h"
#include "arena.h"
#include "obj.h"
#include "structure.h"
#include "shared.h"
#include "channel.h"
#include "buffer.h"
#include "serializer.h"
#include "print.h"

#endif
