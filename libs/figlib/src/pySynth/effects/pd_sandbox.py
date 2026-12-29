"""Launch an offline Pd worker with only its render directory writable on Linux."""

import ctypes as C
import ctypes.util
import errno
import os
from pathlib import Path
import platform
import resource
import sys

# Linux UAPI syscall numbers shared by the supported x86-64 and arm64 ABIs.
CREATE_RULESET, ADD_RULE, RESTRICT_SELF = 444, 445, 446
EXECUTE, WRITE_FILE, READ_FILE, READ_DIR = 1, 2, 4, 8


class Ruleset(C.Structure):
    _fields_ = [("handled_access_fs", C.c_uint64)]


class PathRule(C.Structure):
    _pack_ = 1
    _fields_ = [("allowed_access", C.c_uint64), ("parent_fd", C.c_int32)]


class ArgComparison(C.Structure):
    _fields_ = [("arg", C.c_uint), ("op", C.c_int),
                ("datum_a", C.c_uint64), ("datum_b", C.c_uint64)]


def isolate(executable, directory):
    if not sys.platform.startswith("linux") or platform.machine() not in ("x86_64", "aarch64"):
        raise OSError("Pd import requires Linux with Landlock and seccomp")
    lib = C.CDLL(None, use_errno=True)
    lib.syscall.restype = C.c_long

    def checked(number, *args):
        result = lib.syscall(number, *args)
        if result < 0:
            code = C.get_errno()
            raise OSError(code, os.strerror(code))
        return result

    seccomp_path = ctypes.util.find_library("seccomp")
    if not seccomp_path:
        raise OSError("Pd import requires libseccomp2")
    seccomp = C.CDLL(seccomp_path)
    seccomp.seccomp_init.restype = C.c_void_p
    seccomp.seccomp_init.argtypes = [C.c_uint32]
    seccomp.seccomp_syscall_resolve_name.argtypes = [C.c_char_p]
    seccomp.seccomp_rule_add.argtypes = [C.c_void_p, C.c_uint32, C.c_int, C.c_uint]
    seccomp.seccomp_load.argtypes = [C.c_void_p]
    seccomp.seccomp_release.argtypes = [C.c_void_p]

    abi = checked(CREATE_RULESET, C.c_void_p(), C.c_size_t(0), 1)
    if abi < 3:
        raise OSError("Pd import requires Landlock ABI 3 or newer")
    handled = (1 << 15) - 1
    rules = checked(CREATE_RULESET, C.byref(Ruleset(handled)), C.c_size_t(C.sizeof(Ruleset)), 0)

    def allow(path, access):
        if not os.path.exists(path):
            return
        fd = os.open(path, os.O_PATH | os.O_CLOEXEC)
        try:
            checked(ADD_RULE, rules, 1, C.byref(PathRule(access, fd)), 0)
        finally:
            os.close(fd)

    try:
        for system in ("/usr/lib", "/usr/lib64", "/usr/share/puredata"):
            allow(system, READ_FILE | READ_DIR)
        allow("/etc/ld.so.cache", READ_FILE)
        allow("/dev/null", READ_FILE | WRITE_FILE)
        allow(executable, READ_FILE | EXECUTE)
        for loader in ("/lib64/ld-linux-x86-64.so.2", "/lib/ld-linux-aarch64.so.1"):
            allow(loader, READ_FILE | EXECUTE)
        allow(directory, handled & ~(EXECUTE | (1 << 6) | (1 << 11) | (1 << 12)))
        if lib.prctl(38, 1, 0, 0, 0) != 0:  # PR_SET_NO_NEW_PRIVS
            code = C.get_errno()
            raise OSError(code, os.strerror(code))
        checked(RESTRICT_SELF, rules, 0)
    finally:
        os.close(rules)

    context = seccomp.seccomp_init(0x7fff0000)  # SCMP_ACT_ALLOW
    if not context:
        raise OSError("Could not create the Pd syscall policy")

    def deny(name, err=errno.EPERM, comparison=None):
        number = seccomp.seccomp_syscall_resolve_name(name.encode("ascii"))
        if number < 0:
            return
        arguments = () if comparison is None else (comparison,)
        result = seccomp.seccomp_rule_add(context, 0x00050000 | err, number,
                                          len(arguments), *arguments)
        if result < 0:
            raise OSError(-result, f"Could not restrict {name}")

    try:
        for name in ("socket", "socketpair", "connect", "bind", "listen", "accept",
                     "ptrace", "process_vm_readv", "process_vm_writev", "pidfd_getfd",
                     "kill", "pidfd_send_signal", "unshare", "setns", "fork", "vfork"):
            deny(name)
        deny("clone3", errno.ENOSYS)
        deny("clone", comparison=ArgComparison(0, 7, 0x10000, 0))  # allow threads only
        if seccomp.seccomp_load(context) < 0:
            raise OSError("Could not install the Pd syscall policy")
    finally:
        seccomp.seccomp_release(context)
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    resource.setrlimit(resource.RLIMIT_CPU, (45, 45))
    resource.setrlimit(resource.RLIMIT_FSIZE, (96 * 1024 * 1024,) * 2)
    resource.setrlimit(resource.RLIMIT_AS, (768 * 1024 * 1024,) * 2)


if __name__ == "__main__":
    try:
        executable = str(Path(sys.argv[1]).resolve(strict=True))
        isolate(executable, os.getcwd())
        os.execve(executable, [executable, *sys.argv[2:]], {"HOME": os.getcwd(), "LC_ALL": "C"})
    except OSError as error:
        sys.exit(f"Could not start the isolated Pure Data worker: {error}")
