/*! \file bgi_glue.h
 *  \brief OpenBGI dispatch glue - probe and runtime entry.
 *
 *  Embedding of the public OpenBGI core (github.com/Cytlan/openbgi,
 *  vendored under bgi/openbgi). The probe and the dispatch block in
 *  vile.cpp mirror the ONScripter handover one-to-one, so the runtime
 *  slots into BGIDroidRun exactly like ONScripterRun took over the
 *  NScripter titles.
 */
#ifndef _BGI_GLUE_H_
#define _BGI_GLUE_H_

/*! \brief True when the folder holds a BGI/Ethornell data set
 *  \param Dir Game folder to probe, NULL/empty = process cwd
 *
 *  Content-based: accepts every layout the embedded runtime boots - a
 *  packed data.xp container with a real archive header (the PackFile
 *  or BURIKO ARC20 magic plus a plausible entry table), loose .arc
 *  volumes carrying real BGI archive headers (the unpacked layout of
 *  localizations), or an extracted system/ipl._bp (the disk-fallback
 *  layout). A folder that fails every check falls through into the
 *  ViLE probe chain.
 */
bool BGIDroidProbe(const char *Dir);

/*! \brief OpenBGI runtime entry (embedded API host, bgi/openbgi_host.c)
 *  \param Dir Game folder to run
 *  \return the engine's exit code (0 a clean run), negative when the
 *          host itself failed to come up; a recognized BGI folder must
 *          never fall through into the ViLE probe chain (which would
 *          misread it as an unknown game). The engine log is pointed
 *          at the app-private folder next to the shared launcher log
 *          when --logfile is set; otherwise it lands next to the game.
 */
int BGIDroidRun(const char *Dir);

#endif
