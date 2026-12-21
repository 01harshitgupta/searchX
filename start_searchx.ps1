# Starts SearchX Express API (port 4000) and Next.js Web UI (port 3000)
# Prerequisites (already installed as Windows services):
#   - postgresql-x64-19 (port 5432)
#   - Memurai           (port 6379)

Write-Host "Starting SearchX API (http://localhost:4000)..." -ForegroundColor Cyan
Start-Process powershell -ArgumentList "-NoExit", "-Command", "cd C:\coding\web\first\server; npm start"

Start-Sleep -Seconds 2

Write-Host "Starting SearchX Web (http://localhost:3000)..." -ForegroundColor Green
Start-Process powershell -ArgumentList "-NoExit", "-Command", "cd C:\coding\web\first\web; npm run start"

Write-Host "`nSearchX is launching!" -ForegroundColor Yellow
Write-Host "  Search UI:  http://localhost:3000"
Write-Host "  Admin UI:   http://localhost:3000/admin"
Write-Host "  API Health: http://localhost:4000/api/health"
