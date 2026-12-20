let variant = 'no-psram';
const image = document.getElementById('image');
const target = document.getElementById('target');
function update() {
  const pico = target.value === 'pico';
  const esp32 = target.value === 'esp32';
  const filename = pico ? 'MCU-FPGA-Lab-Pico-Pico-W.uf2' :
    esp32 ? 'MCU-FPGA-Lab-ESP32-' + image.value + '.bin' :
    'MCU-FPGA-Lab-ESP32-S3-' + variant + '-' + image.value + '.bin';
  const info = firmwareManifest[filename];
  document.getElementById('s3-options').hidden = pico;
  document.getElementById('psram-options').hidden = esp32 || pico;
  document.getElementById('filename').textContent = filename;
  document.getElementById('size').textContent = (info.size / 1024).toFixed(1) + ' KiB';
  document.getElementById('hash').textContent = info.sha256;
  const link = document.getElementById('download');
  link.href = '/firmware/' + filename;
  link.textContent = pico ? 'Download .uf2 ↓' : 'Download .bin ↓';
  document.getElementById('install-note').textContent = pico ?
    'Shared Pico / Pico W build (v1.1.0) with Verilog gate primitives, PLL, Wi-Fi, BLE, Classic BT SPP, full 4-bit combinational demos & status.txt. Back up existing firmware first.' :
    esp32 ?
    'Original ESP32 build (v1.1.0) with Verilog gate primitives, PLL, Wi-Fi (UDP 4242), dual-mode BLE + Classic BT SPP & UART console (115200 baud — no native USB OTG). Back up board data first.' :
    'ESP32-S3 build (v1.1.0) with Verilog gate primitives, PLL, Wi-Fi (UDP 4242), BLE GATT & status.txt. Back up important board data first. A full image writes the bootloader, partition table and app. App images require the existing MCU FPGA Lab partition layout.';
  document.getElementById('command').textContent = pico ?
    'Hold BOOTSEL while connecting the Pico or Pico W, then copy ' + filename + ' to RPI-RP2.' :
    'python -m esptool --chip ' + (esp32 ? 'esp32' : 'esp32s3') + ' -p /dev/ttyACM0 write-flash ' +
    (image.value === 'full' ? '0x0 ' : '0x10000 ') + filename;
}
document.querySelectorAll('[data-variant]').forEach(button => {
  button.addEventListener('click', () => {
    variant = button.dataset.variant;
    document.querySelectorAll('[data-variant]').forEach(b => {
      b.classList.toggle('active', b === button);
      b.setAttribute('aria-pressed', String(b === button));
    });
    update();
  });
});
image.addEventListener('change', update);
target.addEventListener('change', update);
update();
