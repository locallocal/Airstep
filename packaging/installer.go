// Per-user Windows installer. Only the embedded application is copied.
package main

import (
	"archive/zip"
	"bufio"
	"bytes"
	_ "embed"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
)

//go:embed payload.zip
var payload []byte

var version string

func unpack(root string) error {
	archive, err := zip.NewReader(bytes.NewReader(payload), int64(len(payload)))
	if err != nil {
		return err
	}
	for _, entry := range archive.File {
		path := filepath.FromSlash(entry.Name)
		if !filepath.IsLocal(path) || !entry.Mode().IsRegular() {
			return fmt.Errorf("invalid entry %s", path)
		}
		target := filepath.Join(root, path)
		if err := os.MkdirAll(filepath.Dir(target), 0755); err != nil {
			return err
		}
		src, err := entry.Open()
		if err != nil {
			return err
		}
		dst, err := os.OpenFile(target, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0644)
		if err != nil {
			src.Close()
			return err
		}
		_, err = io.Copy(dst, src)
		src.Close()
		closeErr := dst.Close()
		if err != nil {
			return err
		}
		if closeErr != nil {
			return closeErr
		}
	}
	return nil
}

func install(root, menu string) error {
	if err := os.MkdirAll(filepath.Dir(root), 0755); err != nil {
		return err
	}
	if err := os.Mkdir(root, 0755); err != nil {
		return err
	}
	if err := unpack(root); err != nil {
		return err
	}
	if err := os.MkdirAll(menu, 0755); err != nil {
		return err
	}
	shortcut := filepath.Join(menu, "Airstep "+version+".cmd")
	out, err := os.OpenFile(shortcut, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0644)
	if err != nil {
		return err
	}
	_, err = fmt.Fprintf(out, "@echo off\r\ncall \"%%LOCALAPPDATA%%\\Airstep\\%s\\Airstep.cmd\"\r\n", version)
	closeErr := out.Close()
	if err != nil {
		return err
	}
	return closeErr
}

func main() {
	local, roaming := os.Getenv("LOCALAPPDATA"), os.Getenv("APPDATA")
	if !filepath.IsAbs(local) || !filepath.IsAbs(roaming) {
		fmt.Println("User profile not found.")
		os.Exit(1)
	}
	root := filepath.Join(local, "Airstep", version)
	menu := filepath.Join(roaming, "Microsoft", "Windows", "Start Menu", "Programs")
	fmt.Printf("Airstep %s requires an existing Python 3.9+.\nInstall into %s and add a Start menu launcher? [y/N] ", version, root)
	in := bufio.NewReader(os.Stdin)
	line, _ := in.ReadString('\n')
	if !strings.EqualFold(strings.TrimSpace(line), "y") {
		return
	}
	err := install(root, menu)
	if err != nil {
		fmt.Println("Setup stopped:", err)
	} else {
		fmt.Println("Installed. Open Airstep from the Start menu.")
	}
	fmt.Println("Press Enter to close.")
	in.ReadString('\n')
	if err != nil {
		os.Exit(1)
	}
}
