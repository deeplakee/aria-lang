#ifndef ARIA_STREAM_CLASS_HPP
#define ARIA_STREAM_CLASS_HPP

namespace aria {

    class GC;
    class ObjClass;

    class StreamClass {
    public:
        static ObjClass* make_class(GC& gc, ObjClass* super);
    };

} // namespace aria

#endif // ARIA_STREAM_CLASS_HPP
