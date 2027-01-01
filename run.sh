cd "$(dirname "$0")"
case "$(uname)" in
    Darwin) driver=coreaudio ;;
    *) driver=pa ;;
esac
exec qemu-system-x86_64 -m 256M -boot d -cdrom bricky.iso -drive file=fat:rw:disk,format=raw \
    -audiodev "$driver",id=snd -machine pcspk-audiodev=snd
