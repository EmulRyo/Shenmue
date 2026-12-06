#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core/fileSystem.h"
#include "cutscene/cutscenePlayer.h"
#include "formats/archive/afs.h"
#include "game/catalog.h"
#include "test.h"

// The catalog of the home screen: the maps of the folder with the names of the database, and every file, each in the
// group of its folder

static void CheckKind(CatalogKind kind, const char* name) {
    uint32_t count, groupCount;
    const CatalogItem* items = Catalog_Items(kind, &count);
    const CatalogGroup* groups = Catalog_Groups(kind, &groupCount);
    CHECK(count > 0, "%s: no item", name);
    // The groups cover the items in order, and each item is in the group of its title
    uint32_t next = 0;
    for (uint32_t g = 0; g < groupCount; g++) {
        CHECK(groups[g].first == next && groups[g].count > 0, "%s: group %s not after the previous one", name,
            groups[g].title);
        for (uint32_t i = groups[g].first; i < groups[g].first + groups[g].count && i < count; i++)
            CHECK(strcmp(items[i].group, groups[g].title) == 0, "%s: %s not in its group", name, items[i].title);
        next = groups[g].first + groups[g].count;
    }
    CHECK_EQ(next, count, "items in the groups");
    Test_Info("%s: %u items in %u groups", name, count, groupCount);
}

void Test_Catalog(const TestContext* context) {
    clock_t start = clock();
    CHECK(Catalog_Build(context->content), "no file in %s", context->content);
    Test_Info("built in %.0f ms", (double)(clock() - start) * 1000.0 / CLOCKS_PER_SEC);
    CheckKind(CATALOG_MAPS, "maps");
    CheckKind(CATALOG_CHARACTERS, "characters");
    CheckKind(CATALOG_SOUNDS, "sounds");
    CheckKind(CATALOG_FILES, "files");

    // The groups of the sounds
    uint32_t groupCount;
    const CatalogGroup* groups = Catalog_Groups(CATALOG_SOUNDS, &groupCount);
    for (uint32_t g = 0; g < groupCount; g++)
        Test_Info("  %s: %u", groups[g].title, groups[g].count);

    // A voice and a character open as the views open them
    uint32_t soundCount;
    const CatalogItem* sounds = Catalog_Items(CATALOG_SOUNDS, &soundCount);
    // The entries of every 50th archive: the first one opens by its name
    uint32_t archives = 0, checked = 0, entries = 0;
    for (uint32_t i = 0; i < soundCount; i++) {
        if (!sounds[i].archive || archives++ % 50 != 0)
            continue;
        uint32_t count;
        char* names = AFS_ListNames(sounds[i].path, &count);
        char path[1200];
        snprintf(path, sizeof(path), "%s/%s", sounds[i].path, names != NULL ? names : "");
        CHECK(names != NULL && FS_FileExists(path), "no entry of %s", sounds[i].path);
        if (names != NULL && checked == 0)
            Test_Info("%s: %u entries, the first %s", sounds[i].title, count, names);
        entries += count;
        checked++;
        free(names);
    }
    Test_Info("%u archives, %u entries in %u of them", archives, entries, checked);
    uint32_t characterCount;
    const CatalogItem* characters = Catalog_Items(CATALOG_CHARACTERS, &characterCount);
    uint32_t models = 0;
    for (uint32_t i = 0; i < characterCount; i++) {
        IPAC_FileList files = { 0 };
        char path[1024];
        const IPAC_File* packed;
        bool found = CutsceneModels_Human(characters[i].path, characters[i].id, &files, path, sizeof(path), &packed);
        models += found;
        if (!found)
            Test_Info("no model: %s %s", characters[i].id, characters[i].title);
        IPAC_FreeFiles(&files);
    }
    Test_Info("%u of %u characters with a model", models, characterCount);
    CHECK(models * 10 >= characterCount * 9, "few characters with a model");

    // Every map opens a mapinfo.bin of the folder, and Dobuita is in the three scenes
    uint32_t count;
    const CatalogItem* maps = Catalog_Items(CATALOG_MAPS, &count);
    uint32_t named = 0, sceneCount = 0;
    const CatalogItem* dobuita = NULL;
    for (uint32_t i = 0; i < count; i++) {
        named += maps[i].map != NULL;
        CHECK(maps[i].path != NULL && FS_FileExists(maps[i].path), "map %s: no mapinfo.bin", maps[i].detail);
        for (int s = 0; s < CATALOG_SCENES; s++) {
            sceneCount += maps[i].scenes[s] != NULL;
            CHECK(maps[i].scenes[s] == NULL || FS_FileExists(maps[i].scenes[s]), "map %s: no scene %d", maps[i].detail,
                s + 1);
        }
        if (strcmp(maps[i].detail, "D000") == 0)
            dobuita = &maps[i];
    }
    Test_Info("%u maps in the database, %u in all the scenes", named, sceneCount);
    CHECK(dobuita != NULL && strcmp(dobuita->title, "Dobuita") == 0 && strcmp(dobuita->group, "Dobuita") == 0,
        "D000 isn't Dobuita");
    CHECK(dobuita != NULL && dobuita->scenes[0] != NULL && dobuita->scenes[1] != NULL && dobuita->scenes[2] != NULL,
        "D000 not in the three scenes");

    // Every file exists
    const CatalogItem* files = Catalog_Items(CATALOG_FILES, &count);
    uint32_t missing = 0;
    for (uint32_t i = 0; i < count; i++)
        missing += !FS_FileExists(files[i].path);
    CHECK_EQ(missing, 0u, "files of the catalog not found");
    Catalog_Free();
}
