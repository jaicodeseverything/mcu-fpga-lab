let variant = 'no-psram';
const image = document.getElementById('image');
function update() {
  const filename = 'MCU-FPGA-Lab-ESP32-S3-' + variant + '-' + image.value + '.bin';
  const info = firmwareManifest[filename];
  document.getElementById('filename').textContent = filename;
  document.getElementById('size').textContent = (info.size / 1024).toFixed(1) + ' KiB';
  document.getElementById('hash').textContent = info.sha256;
  document.getElementById('download').href = '/firmware/' + filename;
  document.getElementById('command').textContent = 'python -m esptool --chip esp32s3 -p /dev/ttyACM0 write-flash ' +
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
update();
