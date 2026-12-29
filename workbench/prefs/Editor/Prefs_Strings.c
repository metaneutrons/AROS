/*********************************************************
** Prefs_Strings.c: locale library support of pref tool **
** Written by T.Pierron, 24-feb-2001                    **
*********************************************************/

#include <libraries/gadtools.h>
#include <libraries/locale.h>

#include <proto/locale.h>

#define  CATCOMP_NUMBERS		/* We will need the string id */
#define  CATCOMP_STRINGS		/* and the english string corresponding to the id */
#include "strings.h"
#ifdef _STRINGS_H
#undef _STRINGS_H
#endif
#define	LocaleInfo				LocaleInfoTmp
#include "../../tools/Edit/strings.h"
#include "catalogs/catalog_version.h"

/* Gadget messages */
STRPTR PrefMsg[] = {
	(STRPTR)MSG_TITLEWIN_STR,
	(STRPTR)MSG_TAB_STR,              (STRPTR)MSG_SEPARATORS_STR,      (STRPTR)MSG_TXTFONT_STR,       (STRPTR)MSG_SCRFONT_STR, (STRPTR)MSG_PUBSCREEN_STR, NULL,
	(STRPTR)MSG_BACKDROP_STR,         (STRPTR)MSG_LEFTMARGIN_STR,      (STRPTR)MSG_AUTOINDENT_STR,    (STRPTR)MSG_EXTEND_STR,  NULL,
	(STRPTR)MSG_PREFSSAVE_STR,        (STRPTR)MSG_USEPREFS_STR,        (STRPTR)MSG_DISCARDPREFS_STR,  NULL,
	NULL,                     (STRPTR)MSG_USEDEF_STR,          (STRPTR)MSG_CHOOSEIT_STR,      NULL,
	NULL,                     (STRPTR)MSG_CLONEPARENT_STR,     NULL,                  NULL, NULL,
	(STRPTR)MSG_COLOR_BACK_STR,       (STRPTR)MSG_COLOR_TEXT_STR,      (STRPTR)MSG_COLOR_FILLTXT_STR, (STRPTR)MSG_COLOR_FILLSEL_STR,
	(STRPTR)MSG_COLOR_MARGINBACK_STR, (STRPTR)MSG_COLOR_MARGINTXT_STR, (STRPTR)MSG_COLOR_SHINE_STR,   (STRPTR)MSG_COLOR_SHADE_STR,
	(STRPTR)MSG_COLOR_PANELBACK_STR,  (STRPTR)MSG_COLOR_PANELTEXT_STR, (STRPTR)MSG_COLOR_GLYPH_STR,   (STRPTR)MSG_COLOR_MARKEDLINES_STR, NULL
};

/* Global error messages (taken from Jano) */
STRPTR Errors[] = {
	(STRPTR)ERR_BADOS_STR,				(STRPTR)ERR_NOASLREQ_STR,
	/*(STRPTR)ERR_NOWRTACCESS_STR,*/		(STRPTR)ERR_NOMEM_STR,
	(STRPTR)ERR_NOGUI_STR,				(STRPTR)ERR_NONAME_STR,
	(STRPTR)ERR_WRITECLIP_STR,		(STRPTR)ERR_OPENCLIP_STR,
	(STRPTR)ERR_LOADFILE_STR,			(STRPTR)ERR_NOTXTINCLIP_STR,
	(STRPTR)ERR_WRONG_TYPE_STR,		(STRPTR)ERR_READCLIP_STR,
	(STRPTR)ERR_NOBRACKET_STR,		(STRPTR)ERR_NOT_FOUND_STR,
	(STRPTR)ERR_LOADFONT_STR,			(STRPTR)ERR_NOPREFEDITOR_STR,
	(STRPTR)ERR_BADPREFSFILE_STR,	(STRPTR)ERR_FILEMODIFIED_STR,
	(STRPTR)ERR_SLC_STR,				(STRPTR)ERR_NOSEARCHTEXT_STR
};


struct NewMenu newmenu[] =
{
	/* Part of strings are shared with Jano */
	{NM_TITLE, (CONST_STRPTR)MSG_PROJECTTITLE_STR, NULL, 0, 0L, NULL},
	{	NM_ITEM, (CONST_STRPTR)MSG_OPENNEWFILE_STR,	 	(CONST_STRPTR)"O", 0, 0L, (APTR)101},
	{	NM_ITEM, (CONST_STRPTR)MSG_SAVEFILEAS_STR,		(CONST_STRPTR)"A", 0, 0L, (APTR)102},
	{	NM_ITEM, (STRPTR)NM_BARLABEL,		NULL,0, 0L, NULL},
	{	NM_ITEM, (CONST_STRPTR)MSG_QUIT_STR,				(CONST_STRPTR)"Q", 0, 0L, (APTR)103},

	{NM_TITLE, (CONST_STRPTR)MSG_EDITTITLE_STR,			NULL, 0, 0L, NULL},
	{	NM_ITEM, (CONST_STRPTR)MSG_RESETDEFAULT_STR,	(CONST_STRPTR)"D", 0, 0L, (APTR)201},
	{	NM_ITEM, (CONST_STRPTR)MSG_LASTSAVED_STR,		(CONST_STRPTR)"L", 0, 0L, (APTR)202},

	{NM_END, 0, 0, 0, 0, 0}
};

/* String ID to quote from catalogs for newmenus (IDs aren't contiguous) */
WORD StrID[] = {
	MSG_PROJECTTITLE, MSG_OPENNEWFILE, MSG_SAVEFILEAS,
	MSG_QUIT,         MSG_EDITTITLE,   MSG_RESETDEFAULT,
	MSG_LASTSAVED
};

#define	EOT(table)		(table+sizeof(table)/sizeof(table[0]))

static void *prefs_cat = NULL;
static void *jano_cat  = NULL;

/*** Localise all strings of the program ***/
void prefs_local(void)
{
	WORD MsgID;
	/* Custom prefs messages */
	if( (prefs_cat = (void *) OpenCatalog(NULL,(CONST_STRPTR)"System/Prefs/EditorPrefs.catalog",OC_Version, CATALOG_VERSION, TAG_DONE)) &&
	    (jano_cat = (void *) OpenCatalog(NULL,(CONST_STRPTR)"System/Tools/Editor.catalog",OC_Version, 1, TAG_DONE)) )
	{
		{	/* Various message of pref */
			STRPTR *str;
			for(str = PrefMsg, MsgID=MSG_TITLEWIN; str < EOT(PrefMsg); str++)
				if(*str != NULL)
					*str = (STRPTR) GetCatalogStr(prefs_cat,MsgID++,*str);
		}
		{	/* NewMenus */
			struct NewMenu *nm;
			for(nm=newmenu,MsgID=0; nm->nm_Type != NM_END; nm++)
				if(nm->nm_Label != NM_BARLABEL)
					nm->nm_Label  = (STRPTR)
						GetCatalogStr(MsgID<5 ? jano_cat : prefs_cat,StrID[MsgID],nm->nm_Label), MsgID++;
		}
		/* Common messages with Jano */
		{
			STRPTR *str;
			for(str = Errors, MsgID=ERR_BADOS; str < EOT(Errors); str++)
				*str = (STRPTR) GetCatalogStr(jano_cat,MsgID++,*str);
		}
	}
}

/*** Free allocated ressource ***/
void free_locale(void)
{
	if(prefs_cat) CloseCatalog(prefs_cat);
	if(jano_cat)  CloseCatalog(jano_cat);
}
