#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#include "runtime.h"
#include <glib.h>

void runtime_initialize(void)
{
    char *executable=NULL;
#ifdef _WIN32
    WCHAR path[32768];
    DWORD length=GetModuleFileNameW(NULL,path,G_N_ELEMENTS(path));
    if (length && length<G_N_ELEMENTS(path)) executable=g_utf16_to_utf8((const gunichar2 *)path,length,NULL,NULL,NULL);
#elif defined(__APPLE__)
    uint32_t size=0;
    _NSGetExecutablePath(NULL,&size);
    char *path=g_malloc(size);
    if (_NSGetExecutablePath(path,&size)==0) executable=g_canonicalize_filename(path,NULL);
    g_free(path);
#endif
    if (!executable) return;
    char *directory=g_path_get_dirname(executable);
#ifdef __APPLE__
    char *resources=g_build_filename(directory,"..","Resources",NULL);
    char *root=g_canonicalize_filename(resources,NULL);
    g_free(resources);
#else
    char *root=g_strdup(directory);
#endif
#ifdef _WIN32
    g_strdelimit(root,"\\",'/');
#endif
    char *schemas=g_build_filename(root,"share","glib-2.0","schemas",NULL);
    if (!g_file_test(schemas,G_FILE_TEST_IS_DIR)) goto done;
    g_setenv("GSETTINGS_SCHEMA_DIR",schemas,TRUE);
    char *share=g_build_filename(root,"share",NULL);
    g_setenv("XDG_DATA_DIRS",share,TRUE);
    g_setenv("GTK_DATA_PREFIX",root,TRUE);
    g_free(share);
    char *fonts=g_build_filename(root,"etc","fonts",NULL);
    if (g_file_test(fonts,G_FILE_TEST_IS_DIR)) g_setenv("FONTCONFIG_PATH",fonts,TRUE);
    g_free(fonts);

    /* Loader cache entries contain absolute paths. Expand the relocatable
     * template into the user's cache so moving/unzipping the bundle works. */
    char *template_path=g_build_filename(root,"lib","gdk-pixbuf-2.0","loaders.cache.in",NULL);
    char *contents=NULL;
    if (g_file_get_contents(template_path,&contents,NULL,NULL)) {
        char **parts=g_strsplit(contents,"@BUNDLE_ROOT@",-1);
        char *escaped=g_strescape(root,NULL);
        char *expanded=g_strjoinv(escaped,parts);
        char *key=g_compute_checksum_for_string(G_CHECKSUM_SHA256,root,-1);
        char *cache_dir=g_build_filename(g_get_user_cache_dir(),"ethernet-messenger",key,NULL);
        char *cache=g_build_filename(cache_dir,"loaders.cache",NULL);
        if (g_mkdir_with_parents(cache_dir,0700)==0 && g_file_set_contents(cache,expanded,-1,NULL))
            g_setenv("GDK_PIXBUF_MODULE_FILE",cache,TRUE);
        else g_warning("Unable to configure packaged image loaders");
        g_free(cache); g_free(cache_dir); g_free(key); g_free(expanded); g_free(escaped);
        g_strfreev(parts); g_free(contents);
    }
    g_free(template_path);
done:
    g_free(schemas); g_free(root); g_free(directory); g_free(executable);
}
