/* Fuzz cJSON 1.7.18 (as ported by qnx-ports): parsing, printing, duplication, comparison and
 * minifying, plus JSON Pointer lookups and JSON Patch from cJSON_Utils.
 *
 * Input: a JSON document. If it contains a NUL byte, the part after it is used as a second
 * document: a JSON Pointer string and a JSON Patch array are tried against the first one. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "cJSON_Utils.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  char *text = malloc(size + 1);
  if (!text) return 0;
  memcpy(text, data, size);
  text[size] = '\0';
  size_t first = strlen(text);                       /* up to the first NUL */
  const char *second = first < size ? text + first + 1 : NULL;

  cJSON *doc = cJSON_ParseWithLength(text, first);
  if (doc) {
    char *p = cJSON_Print(doc);
    char *u = cJSON_PrintUnformatted(doc);
    char *b = cJSON_PrintBuffered(doc, 1, 1);
    char buf[256];
    cJSON_PrintPreallocated(doc, buf, sizeof buf, 0);
    cJSON *copy = cJSON_Duplicate(doc, 1);
    cJSON_Compare(doc, copy, 1);
    cJSON_Compare(doc, copy, 0);
    if (second) {
      cJSONUtils_GetPointer(doc, second);
      cJSONUtils_GetPointerCaseSensitive(doc, second);
      cJSON *patch = cJSON_Parse(second);
      if (patch) {
        cJSONUtils_ApplyPatches(copy, patch);
        cJSON *diff = cJSONUtils_GeneratePatches(doc, copy);
        cJSON_Delete(diff);
        cJSON_Delete(patch);
      }
    }
    cJSONUtils_SortObject(copy);
    cJSON_Delete(copy);
    free(p);
    free(u);
    free(b);
    cJSON_Delete(doc);
  }

  cJSON_Minify(text);                                /* works in place on the first document */
  free(text);
  return 0;
}
