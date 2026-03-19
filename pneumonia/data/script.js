let currentBreathingPhase = 'rest'; // 'rest', 'inspire', 'expire'
let resultAnimationPlayed = false; // BARU: Penanda agar animasi tidak berulang

function updateData() {
  fetch('/data')
    .then(response => response.json())
    .then(data => {
      document.getElementById('rr').innerText = data.rr.toFixed(1);
      document.getElementById('breaths').innerText = data.breaths;
      document.getElementById('seconds').innerText = data.seconds;
      document.getElementById('axis').innerText = data.axis;
      document.getElementById('pattern').innerText = data.pattern;

      let statusEl = document.getElementById('status');
      statusEl.innerText = data.status;
      statusEl.className = 'status'; // Reset class
      
      // Update status visual sistem
      if (data.status.includes("Kalibrasi Axis")) {
        statusEl.classList.add('phase-calibration');
      } else if (data.status.includes("Kalibrasi Napas")) {
        statusEl.classList.add('phase-calibration');
      } else if (data.status.includes("Monitoring")) {
        statusEl.classList.add('phase-monitoring');
      } else if (data.status.includes("Selesai")) {
        statusEl.classList.add('phase-complete');
        resultAnimationPlayed = true; // BARU: Tandai jika sudah selesai
      } else {
        statusEl.classList.add('phase-init');
      }

      // Update diagnosis visual
      let diagEl = document.getElementById('diagnosis');
      let diagIconEl = document.getElementById('diagnosis-icon');
      
      diagEl.innerText = data.diagnosis || '--';
      diagEl.className = 'diagnosis-text'; // Reset class
      diagIconEl.className = 'diagnosis-icon fas'; // Reset class dan default ikon
      
      if (data.diagnosis.includes("NORMAL")) {
        diagEl.classList.add('diagnosis-NORMAL');
        diagIconEl.classList.add('fa-smile');
      } else if (data.diagnosis.includes("BORDERLINE")) {
        diagEl.classList.add('diagnosis-BORDERLINE');
        diagIconEl.classList.add('fa-meh');
      } else if (data.diagnosis.includes("TAKIPNEA") || data.diagnosis.includes("BRADIPNEA")) {
        diagEl.classList.add('diagnosis-DANGER');
        diagIconEl.classList.add('fa-frown');
      } else {
        diagEl.classList.add('diagnosis-init');
        diagIconEl.classList.add('fa-question-circle');
      }

      // BARU: Tambahkan kelas animasi jika hasil sudah selesai & animasi belum diputar
      if (resultAnimationPlayed && !diagIconEl.classList.contains('animate-result')) {
        diagIconEl.classList.add('animate-result');
      }

      // Breathing animation based on status
      let breathingCircle = document.getElementById('breathing-indicator');
      // ... (sisa kode ini sama persis) ...
      if (data.status.includes("INSPIRASI") && currentBreathingPhase !== 'inspire') {
        breathingCircle.classList.remove('expire');
        breathingCircle.classList.add('inspire');
        currentBreathingPhase = 'inspire';
      } else if (data.status.includes("Ekspirasi") && currentBreathingPhase !== 'expire') {
        breathingCircle.classList.remove('inspire');
        breathingCircle.classList.add('expire');
        currentBreathingPhase = 'expire';
      } else if (data.status.includes("PEAK+") && currentBreathingPhase !== 'inspire') { 
        breathingCircle.classList.remove('expire');
        breathingCircle.classList.add('inspire');
        currentBreathingPhase = 'inspire';
      } else if (data.status.includes("PEAK-") && currentBreathingPhase !== 'expire') { 
        breathingCircle.classList.remove('inspire');
        breathingCircle.classList.add('expire');
        currentBreathingPhase = 'expire';
      } else if (!data.status.includes("INSPIRASI") && !data.status.includes("Ekspirasi") &&
                 !data.status.includes("PEAK+") && !data.status.includes("PEAK-") && (currentBreathingPhase !== 'rest')) {
        breathingCircle.classList.remove('inspire', 'expire');
        currentBreathingPhase = 'rest';
      }

    })
    .catch(error => console.error('Error fetching data:', error));
}

// Panggil updateData setiap 1 detik
setInterval(updateData, 1000);

// Inisialisasi awal saat halaman dimuat
document.addEventListener('DOMContentLoaded', () => {
    updateData(); // Panggil sekali untuk memastikan tampilan awal
});