/* The modules of FreeType that ween32 builds: the TrueType driver and the
 * sfnt tables it stands on. No renderer: ween32 scan-converts the outlines
 * itself (src/scanconv.c). */
FT_USE_MODULE( FT_Driver_ClassRec, tt_driver_class )
FT_USE_MODULE( FT_Module_Class, sfnt_module_class )
