// Emacs style mode select   -*- C++ -*- 
//-----------------------------------------------------------------------------
//
// $Id:$
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// $Log:$
//
// DESCRIPTION:
//	Handles WAD file header, directory, lump I/O.
//
//-----------------------------------------------------------------------------


static const char
rcsid[] = "$Id: w_wad.c,v 1.5 1997/02/03 16:47:57 b1 Exp $";


#include <ctype.h>
#include "i_compat.h"

#include "doomtype.h"
#include "m_swap.h"
#include "i_system.h"
#include "z_zone.h"

#ifdef __GNUG__
#pragma implementation "w_wad.h"
#endif
#include "w_wad.h"






//
// GLOBALS
//

// Location of each lump on disk.
lumpinfo_t*		lumpinfo;		
int			numlumps;

void**			lumpcache;


#define strcmpi	strcasecmp

void W_Uppercase (char* s)
{
    while (*s) { *s = toupper(*s); s++; }
}

int W_FileLength (int handle) 
{ 
    struct stat	fileinfo;
    
    if (fstat (handle,&fileinfo) == -1)
	I_Error ("Error fstating");

    return fileinfo.st_size;
}


void
ExtractFileBase
( char*		path,
  char*		dest )
{
    char*	src;
    int		length;

    src = path + strlen(path) - 1;
    
    // back up until a \ or the start
    while (src != path
	   && *(src-1) != '\\'
	   && *(src-1) != '/')
    {
	src--;
    }
    
    // copy up to eight characters
    memset (dest,0,8);
    length = 0;
    
    while (*src && *src != '.')
    {
	if (++length == 9)
	    I_Error ("Filename base of %s >8 chars",path);

	*dest++ = toupper((int)*src++);
    }
}





//
// LUMP BASED ROUTINES.
//

//
// W_AddFile
// All files are optional, but at least one file must be
//  found (PWAD, if all required lumps are present).
// Files with a .wad extension are wadlink files
//  with multiple lumps.
// Other files are single lumps with the base filename
//  for the lump name.
//
// If filename starts with a tilde, the file is handled
//  specially to allow map reloads.
// But: the reload feature is a fragile hack...

int			reloadlump;
char*			reloadname;


// DERP: launchers hand every enabled mod to every port, so a file this
// engine cannot read is skipped with a note rather than ending the game.
// ZIP-based archives (.pk3, .pk7, .ipk3...) start with "PK\3\4"; a single
// lump takes its name from a file base of at most 8 characters.
static boolean W_IsArchive (int handle)
{
    char	magic[4];
    boolean	archive;

    archive = read (handle, magic, 4) == 4 && !memcmp (magic, "PK\3\4", 4);
    lseek (handle, 0, SEEK_SET);
    return archive;
}

static boolean W_LumpNameFits (char *filename)
{
    char*	base;
    int		length;

    base = filename + strlen(filename);
    while (base != filename && base[-1] != '\\' && base[-1] != '/')
	base--;
    for (length = 0; base[length] && base[length] != '.'; length++)
	;
    return length <= 8;
}

// The lumps of each file that says it is an IWAD: [first, end).
static int iwadrange[8][2];
static int iwadranges;

static int W_LumpInIwad (int lump)
{
    for (int i = 0; i < iwadranges; ++i)
	if (lump >= iwadrange[i][0] && lump < iwadrange[i][1]) return 1;
    return 0;
}

//
// W_LumpIsStockArt
// True when a lump is the IWAD's own: from the IWAD, or a PWAD's copy of an
// IWAD lump of the same name, byte for byte (Back to Saturn X carries
// copies of Doom II's patches). The renderer's guesses about artwork no
// name list knows look only at a PWAD's own art.
//
int W_LumpIsStockArt (int lump)
{
    static signed char *known;
    static int knownlumps;
    if (lump < 0 || lump >= numlumps) return 0;
    if (knownlumps != numlumps)
    {
	free (known);
	known = calloc (numlumps, 1);
	knownlumps = known ? numlumps : 0;
	if (!known) return 0;
    }
    if (known[lump]) return known[lump] > 0;
    int stock = W_LumpInIwad (lump);
    for (int i = 0; !stock && i < iwadranges; ++i)
	for (int j = iwadrange[i][0]; j < iwadrange[i][1] && !stock; ++j)
	{
	    if (strncasecmp (lumpinfo[j].name, lumpinfo[lump].name, 8)
		|| lumpinfo[j].size != lumpinfo[lump].size) continue;
	    int size = lumpinfo[lump].size;
	    byte *a = malloc (size ? size : 1), *b = malloc (size ? size : 1);
	    if (a && b)
	    {
		W_ReadLump (j, a);
		W_ReadLump (lump, b);
		stock = !memcmp (a, b, size);
	    }
	    free (a);
	    free (b);
	}
    known[lump] = stock ? 1 : -1;
    return stock;
}

void W_AddFile (char *filename)
{
    wadinfo_t		header;
    lumpinfo_t*		lump_p;
    unsigned		i;
    int			handle;
    int			length;
    int			startlump;
    filelump_t*		fileinfo;
    filelump_t		singleinfo;
    int			storehandle;
    
    // open the file and add to directory

    // handle reload indicator.
    if (filename[0] == '~')
    {
	filename++;
	reloadname = filename;
	reloadlump = numlumps;
    }
		
    if ( (handle = open (filename,O_RDONLY | O_BINARY)) == -1)
    {
	printf (" couldn't open %s\n",filename);
	return;
    }

    if (W_IsArchive (handle))
    {
	printf (" skipping %s: archives such as .pk3 are not supported\n",filename);
	close (handle);
	return;
    }
    if (strcmpi (filename+strlen(filename)-3 , "wad" )
	&& !W_LumpNameFits (filename))
    {
	printf (" skipping %s: a lump file's name base must be 8 characters"
		" or less\n",filename);
	close (handle);
	return;
    }

    printf (" adding %s\n",filename);
    startlump = numlumps;
	
    if (strcmpi (filename+strlen(filename)-3 , "wad" ) )
    {
	// single lump file
	fileinfo = &singleinfo;
	singleinfo.filepos = 0;
	singleinfo.size = LONG(W_FileLength(handle));
	ExtractFileBase (filename, singleinfo.name);
	numlumps++;
    }
    else 
    {
	// WAD file
	read (handle, &header, sizeof(header));
	if (!strncmp(header.identification,"IWAD",4) && iwadranges < 8)
	{
	    iwadrange[iwadranges][0] = startlump;
	    iwadrange[iwadranges++][1] = startlump + LONG(header.numlumps);
	}
	if (strncmp(header.identification,"IWAD",4))
	{
	    // Homebrew levels?
	    if (strncmp(header.identification,"PWAD",4))
	    {
		I_Error ("Wad file %s doesn't have IWAD "
			 "or PWAD id\n", filename);
	    }
	    
	    // ???modifiedgame = true;		
	}
	header.numlumps = LONG(header.numlumps);
	header.infotableofs = LONG(header.infotableofs);
	length = header.numlumps*sizeof(filelump_t);
	fileinfo = alloca (length);
	lseek (handle, header.infotableofs, SEEK_SET);
	read (handle, fileinfo, length);
	numlumps += header.numlumps;
    }

    
    // Fill in lumpinfo
    lumpinfo = realloc (lumpinfo, numlumps*sizeof(lumpinfo_t));

    if (!lumpinfo)
	I_Error ("Couldn't realloc lumpinfo");

    lump_p = &lumpinfo[startlump];
	
    storehandle = reloadname ? -1 : handle;
	
    for (i=startlump ; i<numlumps ; i++,lump_p++, fileinfo++)
    {
	lump_p->handle = storehandle;
	lump_p->position = LONG(fileinfo->filepos);
	lump_p->size = LONG(fileinfo->size);
	strncpy (lump_p->name, fileinfo->name, 8);
    }
	
    if (reloadname)
	close (handle);
}




//
// W_Reload
// Flushes any of the reloadable lumps in memory
//  and reloads the directory.
//
void W_Reload (void)
{
    wadinfo_t		header;
    int			lumpcount;
    lumpinfo_t*		lump_p;
    unsigned		i;
    int			handle;
    int			length;
    filelump_t*		fileinfo;
	
    if (!reloadname)
	return;
		
    if ( (handle = open (reloadname,O_RDONLY | O_BINARY)) == -1)
	I_Error ("W_Reload: couldn't open %s",reloadname);

    read (handle, &header, sizeof(header));
    lumpcount = LONG(header.numlumps);
    header.infotableofs = LONG(header.infotableofs);
    length = lumpcount*sizeof(filelump_t);
    fileinfo = alloca (length);
    lseek (handle, header.infotableofs, SEEK_SET);
    read (handle, fileinfo, length);
    
    // Fill in lumpinfo
    lump_p = &lumpinfo[reloadlump];
	
    for (i=reloadlump ;
	 i<reloadlump+lumpcount ;
	 i++,lump_p++, fileinfo++)
    {
	if (lumpcache[i])
	    Z_Free (lumpcache[i]);

	lump_p->position = LONG(fileinfo->filepos);
	lump_p->size = LONG(fileinfo->size);
    }
	
    close (handle);
}



//
// Flat and sprite merging.
// PWADs add flats between their own F_START/F_END or FF_START/FF_END
//  markers, and sprites between S_START/S_END or SS_START/SS_END
//  (the DeuTex and Boom convention, mixed freely: Aliens TC opens with
//  SS_START and closes with S_END). The engine only sees one range of
//  each, so every marked block is gathered, in load order, into one
//  block at the end of the directory. Sprites go first, flats last.
//
static int	mergedflatstart = -1;	// first merged flat
static int	mergedflatend = -1;	// one past the last merged flat

static boolean W_IsMarker (char* name, char* marker)
{
    // FF_START matches F_START, SS_END matches S_END.
    return !strncasecmp (name, marker, 8)
	|| (toupper (name[0]) == marker[0] && !strncasecmp (name+1, marker, 7));
}

// Returns the index of the first merged lump, or -1 if nothing moved.
static int W_MergeBlock (char* start, char* end)
{
    lumpinfo_t*	merged;
    int		i;
    int		first;
    int		blocks = 0;
    int		nummerged = 0;
    int		numother = 0;
    boolean	inside = false;

    for (i=0 ; i<numlumps ; i++)
	if (W_IsMarker (lumpinfo[i].name, start))
	    blocks++;

    // A single block is already contiguous; the reload hack needs
    //  its lumps to stay where they were loaded.
    if (blocks < 2 || reloadname)
	return -1;

    merged = malloc (numlumps*sizeof(*merged));
    if (!merged)
	I_Error ("Couldn't allocate %s directory", start);

    for (i=0 ; i<numlumps ; i++)
    {
	if (W_IsMarker (lumpinfo[i].name, start))
	    inside = true;
	else if (W_IsMarker (lumpinfo[i].name, end))
	    inside = false;
	else if (inside)
	    merged[nummerged++] = lumpinfo[i];
	else
	    lumpinfo[numother++] = lumpinfo[i];
    }

    memset (&lumpinfo[numother], 0, sizeof(*lumpinfo));
    strncpy (lumpinfo[numother].name, start, 8);
    first = numother+1;
    memcpy (&lumpinfo[first], merged, nummerged*sizeof(*merged));
    memset (&lumpinfo[first+nummerged], 0, sizeof(*lumpinfo));
    strncpy (lumpinfo[first+nummerged].name, end, 8);
    numlumps = first+nummerged+1;
    free (merged);
    return first;
}

static void W_MergeMarkedLumps (void)
{
    W_MergeBlock ("S_START", "S_END");

    mergedflatstart = mergedflatend = -1;
    mergedflatstart = W_MergeBlock ("F_START", "F_END");
    if (mergedflatstart >= 0)
	mergedflatend = numlumps-1;
}



//
// W_InitMultipleFiles
// Pass a null terminated list of files to use.
// All files are optional, but at least one file
//  must be found.
// Files with a .wad extension are idlink files
//  with multiple lumps.
// Other files are single lumps with the base filename
//  for the lump name.
// Lump names can appear multiple times.
// The name searcher looks backwards, so a later file
//  does override all earlier ones.
//
void W_InitMultipleFiles (char** filenames)
{	
    int		size;
    
    // open all the files, load headers, and count lumps
    numlumps = 0;

    // will be realloced as lumps are added
    lumpinfo = malloc(1);	

    for ( ; *filenames ; filenames++)
	W_AddFile (*filenames);

    if (!numlumps)
	I_Error ("W_InitFiles: no files found");

    W_MergeMarkedLumps ();

    // set up caching
    size = numlumps * sizeof(*lumpcache);
    lumpcache = malloc (size);
    
    if (!lumpcache)
	I_Error ("Couldn't allocate lumpcache");

    memset (lumpcache,0, size);
}




//
// W_InitFile
// Just initialize from a single file.
//
void W_InitFile (char* filename)
{
    char*	names[2];

    names[0] = filename;
    names[1] = NULL;
    W_InitMultipleFiles (names);
}



//
// W_NumLumps
//
int W_NumLumps (void)
{
    return numlumps;
}



//
// W_CheckNumForName
// Returns -1 if name not found.
//

int W_CheckNumForName (char* name)
{
    union {
	char	s[9];
	int	x[2];
	
    } name8;
    
    int		v1;
    int		v2;
    lumpinfo_t*	lump_p;

    // make the name into two integers for easy compares
    strncpy (name8.s,name,8);

    // in case the name was a fill 8 chars
    name8.s[8] = 0;

    // case insensitive
    W_Uppercase (name8.s);		

    v1 = name8.x[0];
    v2 = name8.x[1];


    // scan backwards so patch lump files take precedence
    lump_p = lumpinfo + numlumps;

    while (lump_p-- != lumpinfo)
    {
	// Merged flats sit after every other lump; search them last
	//  so they don't hide a PWAD graphic with the same name.
	if (lump_p - lumpinfo >= mergedflatstart
	    && lump_p - lumpinfo < mergedflatend)
	    continue;
	if ( *(int *)lump_p->name == v1
	     && *(int *)&lump_p->name[4] == v2)
	{
	    return lump_p - lumpinfo;
	}
    }

    return W_CheckFlatLump (name8.s, mergedflatstart, mergedflatend);
}


//
// W_CheckFlatLump
// Returns the last lump in [first, end) with the given name, or -1.
//
int W_CheckFlatLump (char* name, int first, int end)
{
    char	name8[8];
    int		i;

    strncpy (name8, name, 8);
    for (i=end-1 ; i>=first ; i--)
	if (!strncasecmp (lumpinfo[i].name, name8, 8))
	    return i;

    // TFB. Not found.
    return -1;
}




//
// W_GetNumForName
// Calls W_CheckNumForName, but bombs out if not found.
//
int W_GetNumForName (char* name)
{
    int	i;

    i = W_CheckNumForName (name);
    
    if (i == -1)
      I_Error ("W_GetNumForName: %s not found!", name);
      
    return i;
}


//
// W_LumpLength
// Returns the buffer size needed to load the given lump.
//
int W_LumpLength (int lump)
{
    if (lump >= numlumps)
	I_Error ("W_LumpLength: %i >= numlumps",lump);

    return lumpinfo[lump].size;
}



//
// W_ReadLump
// Loads the lump into the given buffer,
//  which must be >= W_LumpLength().
//
void
W_ReadLump
( int		lump,
  void*		dest )
{
    int		c;
    lumpinfo_t*	l;
    int		handle;
	
    if (lump >= numlumps)
	I_Error ("W_ReadLump: %i >= numlumps",lump);

    l = lumpinfo+lump;
	
    // ??? I_BeginRead ();
	
    if (l->handle == -1)
    {
	// reloadable file, so use open / read / close
	if ( (handle = open (reloadname,O_RDONLY | O_BINARY)) == -1)
	    I_Error ("W_ReadLump: couldn't open %s",reloadname);
    }
    else
	handle = l->handle;
		
    lseek (handle, l->position, SEEK_SET);
    c = read (handle, dest, l->size);

    if (c < l->size)
	I_Error ("W_ReadLump: only read %i of %i on lump %i",
		 c,l->size,lump);	

    if (l->handle == -1)
	close (handle);
		
    // ??? I_EndRead ();
}




//
// W_CacheLumpNum
//
void*
W_CacheLumpNum
( int		lump,
  int		tag )
{
    byte*	ptr;

    if ((unsigned)lump >= numlumps)
	I_Error ("W_CacheLumpNum: %i >= numlumps",lump);
		
    if (!lumpcache[lump])
    {
	// read the lump in
	
	//printf ("cache miss on lump %i\n",lump);
	ptr = Z_Malloc (W_LumpLength (lump), tag, &lumpcache[lump]);
	W_ReadLump (lump, lumpcache[lump]);
    }
    else
    {
	//printf ("cache hit on lump %i\n",lump);
	// Only ever toward more permanent (a lower tag). Vanilla took the caller's tag as it came,
	// so a PU_CACHE look at a lump the game keeps PU_STATIC behind a raw pointer made it
	// purgeable under that pointer: the F4 panel's small font reading STCFN left hu_font
	// pointing at memory the zone later gave to other lumps, and the menus' text came out
	// garbled, blank, or as a BTSX pinkie. Code that means to let a lump go says so with
	// Z_ChangeTag, as Doom's own does.
	if (tag < ((memblock_t *)((byte *)lumpcache[lump] - sizeof(memblock_t)))->tag)
	    Z_ChangeTag (lumpcache[lump],tag);
    }
	
    return lumpcache[lump];
}



//
// W_CacheLumpName
//
void*
W_CacheLumpName
( char*		name,
  int		tag )
{
    return W_CacheLumpNum (W_GetNumForName(name), tag);
}


//
// W_Profile
//
int		info[2500][10];
int		profilecount;

void W_Profile (void)
{
    int		i;
    memblock_t*	block;
    void*	ptr;
    char	ch;
    FILE*	f;
    int		j;
    char	name[9];
	
	
    for (i=0 ; i<numlumps ; i++)
    {	
	ptr = lumpcache[i];
	if (!ptr)
	{
	    ch = ' ';
	    continue;
	}
	else
	{
	    block = (memblock_t *) ( (byte *)ptr - sizeof(memblock_t));
	    if (block->tag < PU_PURGELEVEL)
		ch = 'S';
	    else
		ch = 'P';
	}
	info[i][profilecount] = ch;
    }
    profilecount++;
	
    f = fopen ("waddump.txt","w");
    name[8] = 0;

    for (i=0 ; i<numlumps ; i++)
    {
	memcpy (name,lumpinfo[i].name,8);

	for (j=0 ; j<8 ; j++)
	    if (!name[j])
		break;

	for ( ; j<8 ; j++)
	    name[j] = ' ';

	fprintf (f,"%s ",name);

	for (j=0 ; j<profilecount ; j++)
	    fprintf (f,"    %c",info[i][j]);

	fprintf (f,"\n");
    }
    fclose (f);
}


