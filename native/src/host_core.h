/* The helper's command handling, independent of transport (native messaging or CLI). */
#ifndef HOST_CORE_H
#define HOST_CORE_H

#include "json.h"

#define HOST_VERSION "1.1.0"

typedef struct host host;

/* mock_profile: NULL for real monitors, else "u3425we", "noddc" or "none". */
host *host_create(const char *mock_profile);
void host_destroy(host *h);

/* Handles one request object and returns a new response object (caller frees), never NULL.
 * The response always has "id" (the request's id cloned, or null) and "ok". */
json_value *host_handle(host *h, const json_value *request);

#endif
