/*
    Copyright 2016-2021 Arisotura

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#include <stdio.h>
#include <string.h>
#include "Savestate.h"
#include "Platform.h"

#ifdef __LIBRETRO__
#define fclose(stream) memstream_close(stream)
#define fread(data, len, count, stream) (memstream_read(stream, data, len) == (len) ? (count) : 0)
#define fwrite(data, len, count, stream) (memstream_write(stream, data, len) == (len) ? (count) : 0)
#define fseek(stream, offset, mask) memstream_seek(stream, offset, mask)
#define ftell(stream) memstream_pos(stream)
#endif

/*
    Savestate format

    header:
    00 - magic MELN
    04 - version major
    06 - version minor
    08 - length
    0C - reserved (should be game serial later!)

    section header:
    00 - section magic
    04 - section length
    08 - reserved
    0C - reserved

    Implementation details

    version difference:
    * different major means savestate file is incompatible
    * different minor means adjustments may have to be made
*/

#ifdef __LIBRETRO__
Savestate::Savestate(void *data, size_t size, bool save)
#else
Savestate::Savestate(const char* filename, bool save)
#endif
{
    const char* magic = "MELN";

    Error = false;

    if (save)
    {
        Saving = true;
#ifdef __LIBRETRO__
        file = memstream_open((uint8_t*)data, size, true);
        if (file == NULL)
        {
            printf("unable to create memstream for savestate\n");
            Error = true;
            return;
        }
#else
        file = Platform::OpenFile(filename, "wb");
        if (!file)
        {
            printf("savestate: file %s doesn't exist\n", filename);
            Error = true;
            return;
        }
#endif

        VersionMajor = SAVESTATE_MAJOR;
        VersionMinor = SAVESTATE_MINOR;

        if (fwrite(magic, 4, 1, file) != 1) Error = true;
        if (fwrite(&VersionMajor, 2, 1, file) != 1) Error = true;
        if (fwrite(&VersionMinor, 2, 1, file) != 1) Error = true;
        if (fseek(file, 8, SEEK_CUR) != 0) Error = true; // length to be fixed later
    }
    else
    {
        Saving = false;
#ifdef __LIBRETRO__
        file = memstream_open((uint8_t*)data, size, false);
        if (file == NULL)
        {
            printf("unable to create memstream for savestate\n");
            Error = true;
            return;
        }
#else
        file = Platform::OpenFile(filename, "rb");
        if (!file)
        {
            printf("savestate: file %s doesn't exist\n", filename);
            Error = true;
            return;
        }
#endif

        u32 len;
        if (fseek(file, 0, SEEK_END) != 0) Error = true;
        len = (u32)ftell(file);
        if (fseek(file, 0, SEEK_SET) != 0) Error = true;

        u32 buf = 0;

        if (fread(&buf, 4, 1, file) != 1) Error = true;
        if (Error || memcmp(&buf, magic, sizeof(buf)) != 0)
        {
            printf("savestate: invalid magic %08X\n", buf);
            Error = true;
            return;
        }

        VersionMajor = 0;
        VersionMinor = 0;

        if (fread(&VersionMajor, 2, 1, file) != 1) Error = true;
        if (VersionMajor != SAVESTATE_MAJOR)
        {
            printf("savestate: bad version major %d, expecting %d\n", VersionMajor, SAVESTATE_MAJOR);
            Error = true;
            return;
        }

        if (fread(&VersionMinor, 2, 1, file) != 1) Error = true;
        if (VersionMinor > SAVESTATE_MINOR)
        {
            printf("savestate: state from the future, %d > %d\n", VersionMinor, SAVESTATE_MINOR);
            Error = true;
            return;
        }

        buf = 0;
        if (fread(&buf, 4, 1, file) != 1) Error = true;
        if (buf != len)
        {
            printf("savestate: bad length %d\n", buf);
            Error = true;
            return;
        }

        if (fseek(file, 4, SEEK_CUR) != 0) Error = true;
    }

    CurSection = -1;
}

Savestate::~Savestate()
{
    Finish();
    if (file) fclose(file);
}

bool Savestate::Finish()
{
    if (Finished) return !Error;
    Finished = true;
    if (!Error && Saving)
    {
        if (CurSection != 0xFFFFFFFF)
        {
            u32 pos = (u32)ftell(file);
            if (fseek(file, CurSection+4, SEEK_SET) != 0) Error = true;

            u32 len = pos - CurSection;
            if (fwrite(&len, 4, 1, file) != 1) Error = true;

            if (fseek(file, pos, SEEK_SET) != 0) Error = true;
        }

        if (fseek(file, 0, SEEK_END) != 0) Error = true;
        u32 len = (u32)ftell(file);
        if (fseek(file, 8, SEEK_SET) != 0) Error = true;
        if (fwrite(&len, 4, 1, file) != 1) Error = true;
    }

    return !Error;
}

void Savestate::Section(const char* magic)
{
    if (Error) return;

    if (Saving)
    {
        if (CurSection != 0xFFFFFFFF)
        {
            u32 pos = (u32)ftell(file);
            if (fseek(file, CurSection+4, SEEK_SET) != 0) Error = true;

            u32 len = pos - CurSection;
            if (fwrite(&len, 4, 1, file) != 1) Error = true;

            if (fseek(file, pos, SEEK_SET) != 0) Error = true;
        }

        CurSection = (u32)ftell(file);

        if (fwrite(magic, 4, 1, file) != 1) Error = true;
        if (fseek(file, 12, SEEK_CUR) != 0) Error = true;
    }
    else
    {
        if (fseek(file, 0x10, SEEK_SET) != 0) Error = true;

        for (;;)
        {
            u32 buf = 0;

            if (fread(&buf, 4, 1, file) != 1) Error = true;
            if (memcmp(&buf, magic, sizeof(buf)) != 0)
            {
                if (Error || buf == 0)
                {
                    printf("savestate: section %s not found. blarg\n", magic);
                    Error = true;
                    return;
                }

                buf = 0;
                if (fread(&buf, 4, 1, file) != 1 || buf < 16 || fseek(file, buf-8, SEEK_CUR) != 0)
                {
                    Error = true;
                    return;
                }
                continue;
            }

            if (fseek(file, 12, SEEK_CUR) != 0) Error = true;
            break;
        }
    }
}

void Savestate::Var8(u8* var)
{
    if (Error) return;

    if (Saving)
    {
        if (fwrite(var, 1, 1, file) != 1) Error = true;
    }
    else
    {
        if (fread(var, 1, 1, file) != 1) Error = true;
    }
}

void Savestate::Var16(u16* var)
{
    if (Error) return;

    if (Saving)
    {
        if (fwrite(var, 2, 1, file) != 1) Error = true;
    }
    else
    {
        if (fread(var, 2, 1, file) != 1) Error = true;
    }
}

void Savestate::Var32(u32* var)
{
    if (Error) return;

    if (Saving)
    {
        if (fwrite(var, 4, 1, file) != 1) Error = true;
    }
    else
    {
        if (fread(var, 4, 1, file) != 1) Error = true;
    }
}

void Savestate::Var64(u64* var)
{
    if (Error) return;

    if (Saving)
    {
        if (fwrite(var, 8, 1, file) != 1) Error = true;
    }
    else
    {
        if (fread(var, 8, 1, file) != 1) Error = true;
    }
}

void Savestate::Bool32(bool* var)
{
    // for compability
    if (Saving)
    {
        u32 val = *var;
        Var32(&val);
    }
    else
    {
        u32 val = 0;
        Var32(&val);
        if (!Error) *var = val != 0;
    }
}

void Savestate::VarArray(void* data, u32 len)
{
    if (Error || !len) return;

    if (Saving)
    {
        if (fwrite(data, len, 1, file) != 1) Error = true;
    }
    else
    {
        if (fread(data, len, 1, file) != 1) Error = true;
    }
}
