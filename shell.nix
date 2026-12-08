{ pkgs ? import <nixpkgs> {} }:

pkgs.mkShell {
  buildInputs = with pkgs; [
    gnumake
    gcc
    gdb

    clang
    clang-tools
    libclang
    
    # pkgsCross.mingwW64.stdenv.cc
    # pkgsCross.mingwW64.windows.pthreads
    
    check
    # wine64
    pkg-config
    
    openssl
  ];

  # clangd (vscode-clangd) runs as a separate process and does not inherit the
  # compiler wrapper's -isystem flags, so it cannot find libc headers such as
  # <ucontext.h> on its own. Generate compile_flags.txt with the real glibc
  # include path so the editor resolves them. Re-run `nix-shell` after a
  # nixpkgs update to refresh the path.
  shellHook = ''
    cat > compile_flags.txt <<EOF
-std=c23
-Iinclude
-isystem
${pkgs.stdenv.cc.libc.dev}/include
EOF
  '';
}
