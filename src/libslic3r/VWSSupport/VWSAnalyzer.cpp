#include "VWSAnalyzer.hpp"

#include "../ExPolygon.hpp"
#include "../Layer.hpp"
#include "../Print.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace Slic3r::VWSSupport {

namespace {

double scaled_area_to_mm2(const double scaled_area)
{
    const double side_mm = unscaled<double>(std::sqrt(std::max(0.0, scaled_area)));
    return side_mm * side_mm;
}

double bbox_span_mm(const BoundingBox &bbox)
{
    if (! bbox.defined)
        return 0.0;
    const Vec2d size = unscaled<double>(bbox.size());
    return std::max(size.x(), size.y());
}

VWSContactPoint make_contact(const Point &point, const double z, const double risk, const VWSConfig &config, const bool forced = false)
{
    VWSContactPoint contact;
    const Vec2d xy = unscaled<double>(point);
    contact.position = Vec3d(xy.x(), xy.y(), z);
    contact.risk = std::clamp(risk, 0.05, 1.0);
    contact.contact_radius_mm = std::max(0.18, config.contact_size_mm * (0.55 + 0.45 * contact.risk));
    contact.forced = forced;
    return contact;
}

void compact_layer_contacts(std::vector<VWSContactPoint> &contacts, const size_t begin, const VWSConfig &config)
{
    if (contacts.size() <= begin + 1)
        return;

    std::vector<VWSContactPoint> candidates(contacts.begin() + begin, contacts.end());
    std::stable_sort(candidates.begin(), candidates.end(), [](const VWSContactPoint &a, const VWSContactPoint &b) {
        if (a.forced != b.forced)
            return a.forced;
        if (std::abs(a.risk - b.risk) > EPSILON)
            return a.risk > b.risk;
        if (std::abs(a.position.y() - b.position.y()) > EPSILON)
            return a.position.y() < b.position.y();
        return a.position.x() < b.position.x();
    });

    const double organic_spacing_mm = std::clamp(3.6 - 1.0 * config.web_density, 2.6, 3.6);
    const double dense_spacing_mm = std::clamp(1.35 - 0.25 * config.web_density, 1.05, 1.35);

    std::vector<VWSContactPoint> kept;
    kept.reserve(candidates.size());
    for (const VWSContactPoint &candidate : candidates) {
        const double candidate_spacing = (candidate.forced || candidate.risk >= 0.95) ? dense_spacing_mm : organic_spacing_mm;
        bool too_close = false;
        for (const VWSContactPoint &existing : kept) {
            if (std::abs(candidate.position.z() - existing.position.z()) > EPSILON)
                continue;
            const double existing_spacing = (existing.forced || existing.risk >= 0.95) ? dense_spacing_mm : organic_spacing_mm;
            const double spacing = std::min(candidate_spacing, existing_spacing);
            if ((candidate.position.head<2>() - existing.position.head<2>()).squaredNorm() < spacing * spacing) {
                too_close = true;
                break;
            }
        }
        if (! too_close)
            kept.push_back(candidate);
    }

    std::sort(kept.begin(), kept.end(), [](const VWSContactPoint &a, const VWSContactPoint &b) {
        if (std::abs(a.position.z() - b.position.z()) > EPSILON)
            return a.position.z() < b.position.z();
        if (std::abs(a.position.y() - b.position.y()) > EPSILON)
            return a.position.y() < b.position.y();
        return a.position.x() < b.position.x();
    });

    contacts.erase(contacts.begin() + begin, contacts.end());
    contacts.insert(contacts.end(), kept.begin(), kept.end());
}

void append_contacts_for_overhang(
    const ExPolygon        &overhang,
    const Layer            &layer,
    const VWSConfig        &config,
    std::vector<VWSContactPoint> &contacts)
{
    const double area_mm2 = scaled_area_to_mm2(area(overhang));
    if (area_mm2 < 0.10)
        return;

    const BoundingBox bbox = get_extents(overhang);
    const Vec2d bbox_size = bbox.defined ? unscaled<double>(bbox.size()) : Vec2d::Zero();
    const double bbox_w = std::max(0.0, bbox_size.x());
    const double bbox_h = std::max(0.0, bbox_size.y());
    const double span = bbox_span_mm(bbox);
    const double min_span = std::min(bbox_w, bbox_h);
    const double bbox_area_mm2 = std::max(1.0, bbox_w * bbox_h);
    const double fill_ratio = std::clamp(area_mm2 / bbox_area_mm2, 0.0, 1.0);
    const double aspect = span / std::max(0.10, min_span);
    const double risk = std::clamp(0.22 + area_mm2 / 80.0 + span / 70.0, 0.05, 1.0);

    const double spacing_mm = std::clamp(5.2 - 2.0 * config.web_density, 2.8, 5.2);
    const coord_t spacing = scaled<coord_t>(spacing_mm);

    const bool large_flat_like =
        area_mm2 >= 120.0 &&
        span >= 18.0 &&
        min_span >= 9.0 &&
        aspect <= 3.4 &&
        fill_ratio >= 0.22;

    if (! large_flat_like && area_mm2 < 0.30 && span < 1.6 && risk < 0.55)
        return;

    if (span < spacing_mm * 1.35 || area_mm2 < 16.0) {
        if (! large_flat_like && area_mm2 < 0.35 && span < 1.8)
            return;
        Point center = bbox.center();
        if (! overhang.contains(center))
            center = overhang.contour.centroid();
        contacts.push_back(make_contact(center, layer.print_z, risk, config, large_flat_like));
        return;
    }

    size_t added = 0;
    const Point safe_center = overhang.contains(bbox.center()) ? bbox.center() : overhang.contour.centroid();

    auto point_inside_overhang = [&](Point p) {
        if (overhang.contains(p))
            return p;

        Vec2d from_p_to_center = (safe_center - p).cast<double>();
        for (double t : { 0.12, 0.25, 0.40, 0.60, 0.80 }) {
            Point nudged(
                coord_t(std::llround(double(p.x()) + from_p_to_center.x() * t)),
                coord_t(std::llround(double(p.y()) + from_p_to_center.y() * t)));
            if (overhang.contains(nudged))
                return nudged;
        }

        return safe_center;
    };

    std::vector<Point> emitted_points;
    emitted_points.reserve(size_t(std::max(8.0, area_mm2 / std::max(1.0, spacing_mm * spacing_mm))));
    const double contact_dedupe_mm = large_flat_like ?
        std::max(0.55, spacing_mm * 0.30) :
        std::max(0.85, spacing_mm * 0.35);
    const double dedupe_dist2 = std::pow(double(scaled<coord_t>(contact_dedupe_mm)), 2.0);

    auto append_contact = [&](Point p, const double point_risk) {
        p = point_inside_overhang(p);
        for (const Point &existing : emitted_points) {
            const Vec2d delta = (p - existing).cast<double>();
            if (delta.squaredNorm() < dedupe_dist2)
                return false;
        }

        emitted_points.push_back(p);
        contacts.push_back(make_contact(p, layer.print_z, point_risk, config, large_flat_like));
        ++ added;
        return true;
    };

    const coord_t perimeter_step = large_flat_like ?
        std::max<coord_t>(scaled<coord_t>(2.6), spacing) :
        scaled<coord_t>(std::clamp(4.8 - 1.2 * config.web_density, 3.4, 4.8));
    auto append_perimeter_contacts = [&](const Polygon &poly) {
        for (size_t i = 0; i < poly.points.size(); ++ i) {
            const Point &a = poly.points[i];
            const Point &b = poly.points[(i + 1) % poly.points.size()];
            const Vec2d delta = (b - a).cast<double>();
            const double len = delta.norm();
            const size_t steps = std::max<size_t>(1, size_t(std::ceil(len / double(perimeter_step))));
            for (size_t s = 0; s <= steps; ++ s) {
                const double t = double(s) / double(steps);
                Point p(
                    coord_t(std::llround(double(a.x()) + delta.x() * t)),
                    coord_t(std::llround(double(a.y()) + delta.y() * t)));
                append_contact(p, std::clamp(risk + 0.08, 0.05, 1.0));
            }
        }
    };

    append_perimeter_contacts(overhang.contour);
    if (large_flat_like)
        for (const Polygon &hole : overhang.holes)
            append_perimeter_contacts(hole);

    if (! large_flat_like) {
        if (added == 0)
            append_contact(safe_center, std::clamp(risk + 0.04, 0.05, 1.0));
        return;
    }

    const double crossing_spacing_mm = std::clamp(3.05 - 0.75 * config.web_density, 2.20, 3.05);
    const double max_radius_mm = std::max(0.5 * span, crossing_spacing_mm);
    const size_t ring_count = std::max<size_t>(2, size_t(std::ceil(max_radius_mm / crossing_spacing_mm)));
    const double spoke_spacing_mm = std::clamp(3.10 - 0.75 * config.web_density, 2.20, 3.10);
    const size_t spoke_count = std::clamp<size_t>(
        size_t(std::ceil(2.0 * 3.14159265358979323846 * max_radius_mm / spoke_spacing_mm)),
        size_t(14),
        size_t(192));
    const Vec2d center = safe_center.cast<double>();

    auto append_polar_crossings = [&](const double ring_phase, const double angle_phase, const double risk_boost) {
        for (size_t ring_id = 0; ring_id < ring_count; ++ ring_id) {
            const double r_mm = (double(ring_id) + 1.0 + ring_phase) * crossing_spacing_mm;
            if (r_mm > max_radius_mm + 0.25 * crossing_spacing_mm)
                continue;
            const coord_t r = scaled<coord_t>(r_mm);
            for (size_t spoke_id = 0; spoke_id < spoke_count; ++ spoke_id) {
                const double angle = 2.0 * 3.14159265358979323846 *
                    (double(spoke_id) + angle_phase) / double(spoke_count);
                const Point p(
                    coord_t(std::llround(center.x() + double(r) * std::cos(angle))),
                    coord_t(std::llround(center.y() + double(r) * std::sin(angle))));
                if (! overhang.contains(p))
                    continue;
                append_contact(p, std::clamp(risk + risk_boost, 0.05, 1.0));
            }
        }
    };

    append_polar_crossings(0.0, 0.0, 0.12);
    append_polar_crossings(0.5, 0.5, 0.06);

    if (added == 0) {
        Point center = bbox.center();
        if (! overhang.contains(center))
            center = overhang.contour.centroid();
        contacts.push_back(make_contact(center, layer.print_z, risk, config, true));
    }
}

} // namespace

std::string VWSAnalysisResult::summary() const
{
    double max_risk = 0.0;
    for (const VWSContactPoint &contact : contacts)
        max_risk = std::max(max_risk, contact.risk);

    std::ostringstream out;
    out << "layers=" << layers.size()
        << " contacts=" << contacts.size()
        << " overhang_area_mm2=" << total_overhang_area_mm2
        << " max_risk=" << max_risk;
    return out.str();
}

VWSAnalysisResult analyze_model_for_contacts(const PrintObject &print_object, const VWSConfig &config)
{
    VWSAnalysisResult result;

    for (const Layer *layer : print_object.layers()) {
        if (layer == nullptr || layer->loverhangs.empty())
            continue;

        VWSLayerRisk layer_risk;
        layer_risk.layer_id = layer->id();
        layer_risk.print_z = layer->print_z;

        const size_t contacts_before = result.contacts.size();
        for (const ExPolygon &overhang : layer->loverhangs) {
            const double area_mm2 = scaled_area_to_mm2(area(overhang));
            layer_risk.overhang_area_mm2 += area_mm2;
            result.total_overhang_area_mm2 += area_mm2;
            append_contacts_for_overhang(overhang, *layer, config, result.contacts);
        }
        compact_layer_contacts(result.contacts, contacts_before, config);

        layer_risk.contact_count = result.contacts.size() - contacts_before;
        if (layer_risk.contact_count > 0)
            result.layers.push_back(layer_risk);
    }

    std::sort(result.contacts.begin(), result.contacts.end(), [](const VWSContactPoint &a, const VWSContactPoint &b) {
        if (std::abs(a.position.z() - b.position.z()) > EPSILON)
            return a.position.z() < b.position.z();
        if (std::abs(a.position.y() - b.position.y()) > EPSILON)
            return a.position.y() < b.position.y();
        return a.position.x() < b.position.x();
    });

    return result;
}

} // namespace Slic3r::VWSSupport
