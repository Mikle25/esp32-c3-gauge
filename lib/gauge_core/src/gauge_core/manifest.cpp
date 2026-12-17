#include "gauge_core/manifest.h"
#include <string.h>

namespace gc
{
size_t parseManifest(const char *text, char out[][VERSION_LEN], size_t maxVersions)
{
    size_t count = 0;
    while (*text && count < maxVersions)
    {
        size_t len = strcspn(text, "\r\n");
        if (len > 0 && len < VERSION_LEN && strspn(text, "0123456789.") >= len)
        {
            memcpy(out[count], text, len);
            out[count++][len] = '\0';
        }
        text += len;
        text += strspn(text, "\r\n");
    }
    return count;
}
}
