#ifndef ARIA_FS_MODULE_HPP
#define ARIA_FS_MODULE_HPP

namespace aria {

    class AriaVM;
    class ObjModule;

    namespace stdlib {

        // module 须在注册期间保持可达。
        void register_fs_exports(AriaVM& host, ObjModule* module);

    } // namespace stdlib

} // namespace aria

#endif // ARIA_FS_MODULE_HPP
